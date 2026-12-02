#include "phys3d/collision/Broadphase.hpp"
#include <algorithm>
#include <cassert>

namespace phys3d {

Broadphase::Broadphase() {
    m_nodes.reserve(64);
    m_leafProxies.reserve(64);
}

void Broadphase::clear() {
    m_nodes.clear();
    m_leafProxies.clear();
    m_unboundedBodies.clear();
    m_root = INVALID_PROXY_ID;
    m_freeList = INVALID_PROXY_ID;
}

ProxyId Broadphase::allocateNode() {
    if (m_freeList != INVALID_PROXY_ID) {
        const ProxyId id = m_freeList;
        m_freeList = m_nodes[id].parent;
        m_nodes[id] = Node{};
        m_nodes[id].height = 0;
        return id;
    }
    const ProxyId id = static_cast<ProxyId>(m_nodes.size());
    Node n{};
    n.height = 0;
    m_nodes.push_back(n);
    return id;
}

void Broadphase::freeNode(ProxyId nodeId) {
    assert(nodeId >= 0 && static_cast<std::size_t>(nodeId) < m_nodes.size());
    m_nodes[nodeId].parent = m_freeList;
    m_nodes[nodeId].left = INVALID_PROXY_ID;
    m_nodes[nodeId].right = INVALID_PROXY_ID;
    m_nodes[nodeId].bodyId = INVALID_BODY_ID;
    m_nodes[nodeId].height = -1;
    m_freeList = nodeId;
}

ProxyId Broadphase::insert(BodyId bodyId, const AABB& tightAABB) {
    const ProxyId proxyId = allocateNode();
    m_nodes[proxyId].aabb = tightAABB.expanded(FAT_MARGIN);
    m_nodes[proxyId].bodyId = bodyId;
    m_nodes[proxyId].height = 0;
    insertLeaf(proxyId);
    m_leafProxies.push_back(proxyId);
    return proxyId;
}

void Broadphase::insertUnbounded(BodyId bodyId) {
    m_unboundedBodies.push_back(bodyId);
}

void Broadphase::remove(ProxyId proxyId) {
    if (proxyId == INVALID_PROXY_ID) {
        return;
    }
    assert(proxyId >= 0 && static_cast<std::size_t>(proxyId) < m_nodes.size());
    assert(m_nodes[proxyId].isLeaf());

    removeLeaf(proxyId);
    freeNode(proxyId);

    auto it = std::find(m_leafProxies.begin(), m_leafProxies.end(), proxyId);
    if (it != m_leafProxies.end()) {
        *it = m_leafProxies.back();
        m_leafProxies.pop_back();
    }
}

void Broadphase::removeUnbounded(BodyId bodyId) {
    auto it = std::find(m_unboundedBodies.begin(), m_unboundedBodies.end(), bodyId);
    if (it != m_unboundedBodies.end()) {
        *it = m_unboundedBodies.back();
        m_unboundedBodies.pop_back();
    }
}

bool Broadphase::update(ProxyId proxyId, const AABB& tightAABB, const Vec3& displacement) {
    if (proxyId == INVALID_PROXY_ID) {
        return false;
    }
    assert(proxyId >= 0 && static_cast<std::size_t>(proxyId) < m_nodes.size());
    assert(m_nodes[proxyId].isLeaf());

    // If the tight AABB is still contained within the fat AABB (and not excessively shrunk), keep as-is.
    if (m_nodes[proxyId].aabb.contains(tightAABB)) {
        const AABB hugeAABB = tightAABB.expanded(FAT_MARGIN * 4.0f);
        if (hugeAABB.contains(m_nodes[proxyId].aabb)) {
            return false;
        }
    }

    removeLeaf(proxyId);

    AABB fatAABB = tightAABB.expanded(FAT_MARGIN);
    const Vec3 d = displacement * DISPLACEMENT_MULTIPLIER;
    if (d.x < 0.0f) fatAABB.min.x += d.x; else fatAABB.max.x += d.x;
    if (d.y < 0.0f) fatAABB.min.y += d.y; else fatAABB.max.y += d.y;
    if (d.z < 0.0f) fatAABB.min.z += d.z; else fatAABB.max.z += d.z;

    m_nodes[proxyId].aabb = fatAABB;
    insertLeaf(proxyId);
    return true;
}

const AABB& Broadphase::getFatAABB(ProxyId proxyId) const noexcept {
    assert(proxyId >= 0 && static_cast<std::size_t>(proxyId) < m_nodes.size());
    return m_nodes[proxyId].aabb;
}

void Broadphase::insertLeaf(ProxyId leaf) {
    if (m_root == INVALID_PROXY_ID) {
        m_root = leaf;
        m_nodes[m_root].parent = INVALID_PROXY_ID;
        return;
    }

    // Find best sibling using Surface Area Heuristic (SAH)
    const AABB leafAABB = m_nodes[leaf].aabb;
    ProxyId index = m_root;
    while (!m_nodes[index].isLeaf()) {
        const ProxyId left = m_nodes[index].left;
        const ProxyId right = m_nodes[index].right;

        const Scalar area = m_nodes[index].aabb.surfaceArea();
        const AABB combinedAABB = AABB::merge(m_nodes[index].aabb, leafAABB);
        const Scalar combinedArea = combinedAABB.surfaceArea();

        const Scalar cost = 2.0f * combinedArea;
        const Scalar inheritanceCost = 2.0f * (combinedArea - area);

        Scalar costLeft = 0.0f;
        if (m_nodes[left].isLeaf()) {
            costLeft = AABB::merge(leafAABB, m_nodes[left].aabb).surfaceArea() + inheritanceCost;
        } else {
            const Scalar oldArea = m_nodes[left].aabb.surfaceArea();
            const Scalar newArea = AABB::merge(leafAABB, m_nodes[left].aabb).surfaceArea();
            costLeft = (newArea - oldArea) + inheritanceCost;
        }

        Scalar costRight = 0.0f;
        if (m_nodes[right].isLeaf()) {
            costRight = AABB::merge(leafAABB, m_nodes[right].aabb).surfaceArea() + inheritanceCost;
        } else {
            const Scalar oldArea = m_nodes[right].aabb.surfaceArea();
            const Scalar newArea = AABB::merge(leafAABB, m_nodes[right].aabb).surfaceArea();
            costRight = (newArea - oldArea) + inheritanceCost;
        }

        if (cost < costLeft && cost < costRight) {
            break;
        }
        index = (costLeft < costRight) ? left : right;
    }

    const ProxyId sibling = index;
    const ProxyId oldParent = m_nodes[sibling].parent;
    const ProxyId newParent = allocateNode();

    m_nodes[newParent].parent = oldParent;
    m_nodes[newParent].aabb = AABB::merge(leafAABB, m_nodes[sibling].aabb);
    m_nodes[newParent].height = m_nodes[sibling].height + 1;
    m_nodes[newParent].left = sibling;
    m_nodes[newParent].right = leaf;

    m_nodes[sibling].parent = newParent;
    m_nodes[leaf].parent = newParent;

    if (oldParent != INVALID_PROXY_ID) {
        if (m_nodes[oldParent].left == sibling) {
            m_nodes[oldParent].left = newParent;
        } else {
            m_nodes[oldParent].right = newParent;
        }
    } else {
        m_root = newParent;
    }

    syncHierarchy(m_nodes[leaf].parent);
}

void Broadphase::removeLeaf(ProxyId leaf) {
    if (leaf == m_root) {
        m_root = INVALID_PROXY_ID;
        return;
    }

    const ProxyId parent = m_nodes[leaf].parent;
    const ProxyId grandParent = m_nodes[parent].parent;
    const ProxyId sibling = (m_nodes[parent].left == leaf) ? m_nodes[parent].right : m_nodes[parent].left;

    if (grandParent != INVALID_PROXY_ID) {
        if (m_nodes[grandParent].left == parent) {
            m_nodes[grandParent].left = sibling;
        } else {
            m_nodes[grandParent].right = sibling;
        }
        m_nodes[sibling].parent = grandParent;
        freeNode(parent);
        syncHierarchy(grandParent);
    } else {
        m_root = sibling;
        m_nodes[sibling].parent = INVALID_PROXY_ID;
        freeNode(parent);
    }
}

void Broadphase::syncHierarchy(ProxyId index) {
    while (index != INVALID_PROXY_ID) {
        index = balance(index);
        const ProxyId left = m_nodes[index].left;
        const ProxyId right = m_nodes[index].right;
        m_nodes[index].height = 1 + std::max(m_nodes[left].height, m_nodes[right].height);
        m_nodes[index].aabb = AABB::merge(m_nodes[left].aabb, m_nodes[right].aabb);
        index = m_nodes[index].parent;
    }
}

ProxyId Broadphase::balance(ProxyId iA) {
    Node& A = m_nodes[iA];
    if (A.isLeaf() || A.height < 2) {
        return iA;
    }

    const ProxyId iB = A.left;
    const ProxyId iC = A.right;
    Node& B = m_nodes[iB];
    Node& C = m_nodes[iC];

    const std::int32_t balanceFactor = C.height - B.height;

    // Rotate C up
    if (balanceFactor > 1) {
        const ProxyId iF = C.left;
        const ProxyId iG = C.right;
        Node& F = m_nodes[iF];
        Node& G = m_nodes[iG];

        C.left = iA;
        C.parent = A.parent;
        A.parent = iC;

        if (C.parent != INVALID_PROXY_ID) {
            if (m_nodes[C.parent].left == iA) {
                m_nodes[C.parent].left = iC;
            } else {
                m_nodes[C.parent].right = iC;
            }
        } else {
            m_root = iC;
        }

        if (F.height > G.height) {
            C.right = iF;
            A.right = iG;
            G.parent = iA;
            A.aabb = AABB::merge(B.aabb, G.aabb);
            C.aabb = AABB::merge(A.aabb, F.aabb);
            A.height = 1 + std::max(B.height, G.height);
            C.height = 1 + std::max(A.height, F.height);
        } else {
            C.right = iG;
            A.right = iF;
            F.parent = iA;
            A.aabb = AABB::merge(B.aabb, F.aabb);
            C.aabb = AABB::merge(A.aabb, G.aabb);
            A.height = 1 + std::max(B.height, F.height);
            C.height = 1 + std::max(A.height, G.height);
        }
        return iC;
    }

    // Rotate B up
    if (balanceFactor < -1) {
        const ProxyId iD = B.left;
        const ProxyId iE = B.right;
        Node& D = m_nodes[iD];
        Node& E = m_nodes[iE];

        B.left = iA;
        B.parent = A.parent;
        A.parent = iB;

        if (B.parent != INVALID_PROXY_ID) {
            if (m_nodes[B.parent].left == iA) {
                m_nodes[B.parent].left = iB;
            } else {
                m_nodes[B.parent].right = iB;
            }
        } else {
            m_root = iB;
        }

        if (D.height > E.height) {
            B.right = iD;
            A.left = iE;
            E.parent = iA;
            A.aabb = AABB::merge(C.aabb, E.aabb);
            B.aabb = AABB::merge(A.aabb, D.aabb);
            A.height = 1 + std::max(C.height, E.height);
            B.height = 1 + std::max(A.height, D.height);
        } else {
            B.right = iE;
            A.left = iD;
            D.parent = iA;
            A.aabb = AABB::merge(C.aabb, D.aabb);
            B.aabb = AABB::merge(A.aabb, E.aabb);
            A.height = 1 + std::max(C.height, D.height);
            B.height = 1 + std::max(A.height, E.height);
        }
        return iB;
    }

    return iA;
}

void Broadphase::computePairs(std::vector<BroadphasePair>& outPairs) const {
    outPairs.clear();

    std::vector<ProxyId> stack;
    stack.reserve(64);

    // 1. Finite vs Finite pairs via BVH queries
    if (m_root != INVALID_PROXY_ID) {
        for (ProxyId leaf : m_leafProxies) {
            const AABB& queryBox = m_nodes[leaf].aabb;
            const BodyId bodyA = m_nodes[leaf].bodyId;

            stack.clear();
            stack.push_back(m_root);

            while (!stack.empty()) {
                const ProxyId nodeId = stack.back();
                stack.pop_back();
                if (nodeId == INVALID_PROXY_ID || nodeId == leaf) {
                    continue;
                }

                const Node& node = m_nodes[nodeId];
                if (!node.aabb.intersects(queryBox)) {
                    continue;
                }

                if (node.isLeaf()) {
                    // Emit each pair exactly once (bodyA < bodyB)
                    if (bodyA < node.bodyId) {
                        outPairs.push_back({bodyA, node.bodyId});
                    }
                } else {
                    stack.push_back(node.left);
                    stack.push_back(node.right);
                }
            }
        }
    }

    // 2. Unbounded (e.g. infinite planes) vs Finite bodies
    for (BodyId planeId : m_unboundedBodies) {
        for (ProxyId leaf : m_leafProxies) {
            const BodyId otherId = m_nodes[leaf].bodyId;
            if (planeId < otherId) {
                outPairs.push_back({planeId, otherId});
            } else if (otherId < planeId) {
                outPairs.push_back({otherId, planeId});
            }
        }
    }
}

void Broadphase::queryAABB(const AABB& queryAABB, const std::function<bool(BodyId)>& callback) const {
    for (BodyId unboundedId : m_unboundedBodies) {
        if (!callback(unboundedId)) {
            return;
        }
    }

    if (m_root == INVALID_PROXY_ID) {
        return;
    }

    std::vector<ProxyId> stack;
    stack.reserve(64);
    stack.push_back(m_root);

    while (!stack.empty()) {
        const ProxyId nodeId = stack.back();
        stack.pop_back();
        if (nodeId == INVALID_PROXY_ID) {
            continue;
        }

        const Node& node = m_nodes[nodeId];
        if (!node.aabb.intersects(queryAABB)) {
            continue;
        }

        if (node.isLeaf()) {
            if (!callback(node.bodyId)) {
                return;
            }
        } else {
            stack.push_back(node.left);
            stack.push_back(node.right);
        }
    }
}

void Broadphase::raycast(const Ray& ray, const std::function<Scalar(BodyId, Scalar)>& callback) const {
    Ray currentRay = ray;

    // Test unbounded bodies first (usually very few, e.g. ground plane)
    for (BodyId unboundedId : m_unboundedBodies) {
        const Scalar newMax = callback(unboundedId, currentRay.maxDistance);
        if (newMax < currentRay.maxDistance) {
            currentRay.maxDistance = newMax;
        }
        if (currentRay.maxDistance <= 0.0f) {
            return;
        }
    }

    if (m_root == INVALID_PROXY_ID) {
        return;
    }

    std::vector<ProxyId> stack;
    stack.reserve(64);
    stack.push_back(m_root);

    while (!stack.empty()) {
        const ProxyId nodeId = stack.back();
        stack.pop_back();
        if (nodeId == INVALID_PROXY_ID) {
            continue;
        }

        const Node& node = m_nodes[nodeId];
        Scalar tMin = 0.0f;
        Scalar tMax = 0.0f;
        if (!node.aabb.intersectsRay(currentRay, tMin, tMax)) {
            continue;
        }

        if (node.isLeaf()) {
            const Scalar newMax = callback(node.bodyId, currentRay.maxDistance);
            if (newMax < currentRay.maxDistance) {
                currentRay.maxDistance = newMax;
            }
            if (currentRay.maxDistance <= 0.0f) {
                return;
            }
        } else {
            // Push farther child first so nearer child is popped first (faster ray pruning)
            Scalar leftTMin = 0.0f, leftTMax = 0.0f;
            Scalar rightTMin = 0.0f, rightTMax = 0.0f;
            const bool hitLeft = m_nodes[node.left].aabb.intersectsRay(currentRay, leftTMin, leftTMax);
            const bool hitRight = m_nodes[node.right].aabb.intersectsRay(currentRay, rightTMin, rightTMax);

            if (hitLeft && hitRight) {
                if (leftTMin < rightTMin) {
                    stack.push_back(node.right);
                    stack.push_back(node.left);
                } else {
                    stack.push_back(node.left);
                    stack.push_back(node.right);
                }
            } else if (hitLeft) {
                stack.push_back(node.left);
            } else if (hitRight) {
                stack.push_back(node.right);
            }
        }
    }
}

} // namespace phys3d

