#include <set>
#include <cstdlib>
#include <climits>
#include <unordered_map>
#include "common/dtree.h"
#include <cstddef>
#include <utility>
#include <vector>
#include <queue>
#include <iostream>
#include <cassert>
#include <chrono>
#include <limits>
#include <stdexcept>

#include "common/dc_runtime_profile.h"
namespace dcprof = kuzu::common::dc_profile;

namespace kuzu {
namespace algo_extension {

namespace dtree_internal {

    DNode* reroot(DNode * n_w) {
	    dcprof::Scope dcPhase{dcprof::Phase::Reroot};

        if (n_w->parent != nullptr) {
            DNode* ch = n_w;
            DNode* cur = ch->parent;
            n_w->parent = nullptr;
            while (cur != nullptr) {
                DNode* g = cur->parent;
                cur->parent = ch;
                cur->children.erase(ch);
                ch->children.insert(cur);
                ch = cur;
                cur = g;
            }
            while (ch->parent != nullptr) {
                ch->size -= ch->parent->size;
                ch->parent->size += ch->size;
                ch = ch->parent;
            }
        }
        return n_w;
    }

    DNode* link(DNode* n_u, DNode* r_u, DNode* n_v) {
	    dcprof::Scope dcPhase{dcprof::Phase::Link};

        n_v->parent = n_u;
        n_u->children.insert(n_v);

        DNode* c = n_u;
        DNode* new_root = nullptr;
        while (c != nullptr) {
            c->size += n_v->size;
            if(c->size > (r_u->size + n_v->size) / 2 && new_root == nullptr && c->parent != nullptr) {
                new_root = c;
            }
            c = c->parent;
        }

        if (new_root != nullptr) r_u = reroot(new_root);

        return r_u;
    }

    std::pair<DNode*, DNode*> unlink(DNode* n_v) {
	    dcprof::Scope dcPhase{dcprof::Phase::Cut};

        if (n_v->parent == nullptr) {
            return std::make_pair(n_v, n_v);
        }
        DNode* c = n_v;
        while (c->parent != nullptr) {
            c = c->parent;
            c->size -= n_v->size;
        }
        n_v->parent->children.erase(n_v);
        n_v->parent = nullptr;
        return std::make_pair(n_v, c);
    }

    std::pair<DNode*, int> find_root(DNode* node) {
	    dcprof::Scope dcPhase{dcprof::Phase::RootWalk};

        int dist = 0;
        while(node->parent != nullptr) {
	    dcprof::count(dcprof::Counter::RootSteps);

            node = node->parent;
            dist++;
        }
        return std::make_pair(node, dist);
    }

    void insert_edge(int u, int v, std::unordered_map<int, DNode*> &Dtree) {
        dcprof::Scope dcClassify{dcprof::Phase::Classify};
        dcprof::Scope dcLookup{dcprof::Phase::NodeLookup};

        if (Dtree.find(u) == Dtree.end()) {
            Dtree[u] = new DNode(u);
        }

        if (Dtree.find(v) == Dtree.end()) {
            Dtree[v] = new DNode(v);
        }

	    dcLookup.stop();

        std::pair<DNode*, int> res_u = find_root(Dtree[u]);
        DNode* r_u = res_u.first;
        int dist_u = res_u.second;
        std::pair<DNode*, int> res_v = find_root(Dtree[v]);
        DNode* r_v = res_v.first;
        int dist_v = res_v.second;

	    dcClassify.stop();

        if(r_u->key != r_v->key) {
            dcprof::kind("tree");

            insert_te(Dtree[u], Dtree[v], r_u, r_v);
        } else {
            dcprof::kind("non_tree");

            if (Dtree[u]->parent != Dtree[v] && Dtree[v]->parent != Dtree[u])
                insert_nte(r_u, Dtree[u], dist_u, Dtree[v], dist_v);
        }
        //cal_size(Dtree);
    }

    void insert_nte(DNode* r, DNode* n_u, int dist_u, DNode* n_v, int dist_v) {
	    dcprof::Scope dcPhase{dcprof::Phase::NonTreePath};

        if (n_u->nte.find(n_v) != n_u->nte.end() && n_v->nte.find(n_u) != n_v->nte.end()) return;

        if (abs(dist_u - dist_v) < 2) {
	    dcprof::Scope dcNte{dcprof::Phase::NteStorage};

            n_u->nte.insert(n_v);
            n_v->nte.insert(n_u);
            return;
        } else {
            DNode* shallow = nullptr;
            DNode* deep = nullptr;
            if(dist_u < dist_v) {
                deep = n_v;
                shallow = n_u;
            } else {
                deep = n_u;
                shallow = n_v;
            }
            int delta = abs(dist_u - dist_v) - 2;
            DNode* c = deep;
            for(int i = 0; i < delta; i++) c = c->parent;

	        dcprof::Scope dcNte{dcprof::Phase::NteStorage};

            c->parent->nte.insert(c);
            c->nte.insert(c->parent);

	    dcNte.stop();

            unlink(c);
            link(shallow, r, reroot(deep));
            return;
        }
    }

    DNode* insert_te(DNode* n_u, DNode* n_v, DNode* r_u, DNode* r_v) {
        if(r_v->size < r_u->size) {
            return link(n_u, r_u, reroot(n_v));
        } else {
            return link(n_v, r_v, reroot(n_u));
        }
    }

    void delete_nte(DNode* n_u, DNode* n_v) {
	    dcprof::Scope dcPhase{dcprof::Phase::NteStorage};
        n_u->nte.erase(n_v);
        n_v->nte.erase(n_u);
    }

    std::pair<DNode*, DNode*> delete_te(DNode* n_u, DNode* n_v, DeleteDiagnostics& diag) {
	    dcprof::Scope dcClassify{dcprof::Phase::Classify};
        // determine parent and child
        DNode* ch = nullptr;
        if(n_u->parent == n_v) {
            ch = n_u;
        } else if(n_v->parent == n_u) {
            ch = n_v;
        } else {
            // edge does not exist as a tree edge
            return std::make_pair(n_u, n_v);
        }

	    dcprof::kind("tree");
	    dcClassify.stop();

        diag.edgeKind = DeleteDiagnostics::EdgeKind::TREE;
        diag.replacementSearchTriggered = true;

        DNode* root = nullptr;
        std::pair<DNode*, DNode*>res = unlink(ch);
        ch = res.first;
        root = res.second;

        DNode* r_s = nullptr;
        DNode* r_l = nullptr;

        if(ch->size < root->size) {
            r_s = ch;
            r_l = root;
        } else {
            r_s = root;
            r_l = ch;
        }

        const auto searchStart = std::chrono::steady_clock::now();
        std::tuple<DNode*, DNode*, DNode*> res_bfs_sel = BFS_select(r_s, diag);
        diag.replacementSearchElapsedNs =
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - searchStart).count();
        DNode* n_rs = std::get<0>(res_bfs_sel);
        DNode* n_rl = std::get<1>(res_bfs_sel);
        DNode* new_r = std::get<2>(res_bfs_sel);

        if(n_rs == nullptr && n_rl == nullptr) {
            if(new_r != nullptr) r_s = reroot(new_r);
            return std::make_pair(r_s, r_l);
        } else {
	        dcprof::count(dcprof::Counter::ReplacementFound);
            dcprof::Scope dcInstall{dcprof::Phase::ReplacementInstall};

            diag.replacementFound = true;

	        dcprof::Scope dcNte{dcprof::Phase::NteStorage};

            n_rs->nte.erase(n_rl);
            n_rl->nte.erase(n_rs);

	        dcNte.stop();

            return std::make_pair(insert_te(n_rs, n_rl, r_s, r_l), nullptr);
        }
    }

    std::tuple<DNode*, DNode*, DNode*> BFS_select(DNode* r, DeleteDiagnostics& diag) {
	    dcprof::Scope dcPhase{dcprof::Phase::Search};
        dcprof::count(dcprof::Counter::Searches);

        std::queue<DNode*> q;
        q.push(r);

        DNode* new_r = nullptr;
        int S = r->size;
        int min_dist = INT_MAX;

        DNode* n_rs = nullptr;
        DNode* n_rl = nullptr;

        while(!q.empty()) {
            std::queue<DNode*> new_q;
            while(!q.empty()) {
                DNode *node;
                node = q.front();
                q.pop();

                dcprof::count(dcprof::Counter::SearchVertices);

                if (node->size> S / 2 && node->size < S && new_r == nullptr) new_r = node;

                if (!node->nte.empty()) {
                    for (auto it : node->nte) {
			            dcprof::Scope dcCandidate{dcprof::Phase::Candidate};
                        dcprof::count(dcprof::Counter::Candidates);

                        diag.replacementCandidatesScanned++;
                        std::pair <DNode*, int> res_find_root = find_root(it);
                        DNode* rt = res_find_root.first;
                        int dist = res_find_root.second;
                        if(rt->key == r->key) continue;

                        if(dist < min_dist) {
                            min_dist = dist;
                            n_rl = it;
                            n_rs = node;
                        }
                    }
                }
                for (auto it : node->children) new_q.push(it);
            }
            q = new_q;
        }
        return std::make_tuple(n_rs, n_rl, new_r);
    }

    void delete_edge(int u, int v, std::unordered_map<int, DNode*> &Dtree, DeleteDiagnostics& diag) {
	    dcprof::Scope dcClassify{dcprof::Phase::Classify};

        if(Dtree.find(u) == Dtree.end() || Dtree.find(v) == Dtree.end()) {
            return;
        }
        if(Dtree[v]->nte.find(Dtree[u]) != Dtree[v]->nte.end() || Dtree[u]->nte.find(Dtree[v]) != Dtree[u]->nte.end()) {
	    dcprof::kind("non_tree");

            diag.edgeKind = DeleteDiagnostics::EdgeKind::NON_TREE;

	    dcClassify.stop();

            delete_nte(Dtree[u], Dtree[v]);
        } else {
	    dcClassify.stop();
            delete_te(Dtree[u], Dtree[v], diag);
        }
    }

    int query(DNode* n_u, DNode* n_v) {
        DNode* d_u = nullptr;

        while (n_u->parent != nullptr) {
            d_u = n_u;
            n_u = n_u->parent;
        }
        if (d_u != nullptr && d_u->size > n_u->size / 2) n_u = reroot(d_u);

        DNode* d_v = nullptr;
        while (n_v->parent != nullptr) {
            d_v = n_v;
            n_v = n_v->parent;
        }
        if (d_v != nullptr && d_v->size > n_v->size / 2) n_v = reroot(d_v);

        return find_root(n_u).first->key == find_root(n_v).first->key;
    }

    void cal_size(std::unordered_map<int, DNode*> &Dtree) {
        int total_size = 0;
        for(auto it = Dtree.begin(); it != Dtree.end(); it++) {
            size_t key_mem = sizeof(it->first);
            size_t ptr_mem = sizeof(it->second);

            total_size += key_mem + ptr_mem;
        }
        //std::cout << total_size << std::endl;
    }

} // end of namespace dtree_internal

DTree::~DTree() {
    for (auto& entry : nodes) {
        delete entry.second;
    }
}

int DTree::toInternalKey(node_key_t key) {
    if (key < std::numeric_limits<int>::min() || key > std::numeric_limits<int>::max()) {
        throw std::runtime_error("DTree currently only supports node IDs within int range.");
    }
    return static_cast<int>(key);
}

void DTree::insertEdge(node_key_t u, node_key_t v) {
    dcprof::Event dcEvent{"index_insert", "dtree", u, v};

    dtree_internal::insert_edge(toInternalKey(u), toInternalKey(v), nodes);
}

void DTree::deleteEdge(node_key_t u, node_key_t v) {
    dcprof::Event dcEvent{"index_delete", "dtree", u, v};

    lastDeleteDiagnostics_ = DeleteDiagnostics{};
    dtree_internal::delete_edge(toInternalKey(u), toInternalKey(v), nodes, lastDeleteDiagnostics_);
}

bool DTree::connected(node_key_t u, node_key_t v) const {
    auto uIt = nodes.find(toInternalKey(u));
    auto vIt = nodes.find(toInternalKey(v));
    if (uIt == nodes.end() || vIt == nodes.end()) {
        return false;
    }
    return dtree_internal::query(uIt->second, vIt->second) != 0;
}

void DTree::rootPath(node_key_t key, std::vector<node_key_t>& path) const {
    path.push_back(key);
    const auto it = nodes.find(toInternalKey(key));
    if (it == nodes.end()) {
        return;
    }
    for (auto node = it->second->parent; node != nullptr; node = node->parent) {
        path.push_back(node->key);
    }
}

bool DTree::containsNode(node_key_t key) const {
    return nodes.find(toInternalKey(key)) != nodes.end();
}

uint64_t DTree::getNumNodes() const {
    return nodes.size();
}

IndexMemoryFootprint DTree::memoryFootprint() const {
    using Node = dtree_internal::DNode;
    IndexMemoryFootprint result;
    result.numNodes = nodes.size();

    result.bytesNodes =
        sizeof(*this) +
        memory_footprint_detail::mapBucketBytes<int, Node*>(
            nodes.bucket_count(), nodes.size()) +
        nodes.size() *
            (memory_footprint_detail::mapNodeBytes<int, Node*>() +
            sizeof(Node));

    const auto setNodeBytes =
        memory_footprint_detail::setNodeBytes<Node*>();

    for (const auto& [key, node] : nodes) {
        result.numTreeEdges += node->children.size();
        result.numNonTreeEdges += node->nte.size();
    }

    result.bytesEdges =
        (result.numTreeEdges + result.numNonTreeEdges) * setNodeBytes;

    result.numNonTreeEdges /= 2;
    return result;
}

} //namespace algo_extension
} //namespace kuzu
