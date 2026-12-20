"""nn::util::ResDic (the name dictionary of BNTX / BFRES): build the Patricia-tree nodes for a list of names."""


def bit(key, b):
    i = b >> 3
    return (key[len(key) - 1 - i] >> (b & 7)) & 1 if i < len(key) else 0


def first_diff(a, b):
    n = max(len(a), len(b)) * 8
    for k in range(n):
        if bit(a, k) != bit(b, k):
            return k
    return -1


def build(keys):
    """keys: list of bytes. Returns nodes [(ref, left, right, key)], node 0 the root (ref -1, key b'')."""
    nodes = [[-1, 0, 0, b'']]
    for k in keys:
        # search the closest leaf
        node = 0
        child = nodes[0][1]
        while nodes[node][0] < nodes[child][0]:
            node = child
            child = nodes[child][2] if bit(k, nodes[child][0]) else nodes[child][1]
        b = first_diff(k, nodes[child][3])
        # insert: walk again until the next ref is >= b
        node = 0
        child = nodes[0][1]
        side_left = True
        while nodes[node][0] < nodes[child][0] and nodes[child][0] < b:
            node = child
            side_left = not bit(k, nodes[child][0])
            child = nodes[child][1] if side_left else nodes[child][2]
        new = len(nodes)
        if bit(k, b):
            nodes.append([b, child, new, k])
        else:
            nodes.append([b, new, child, k])
        if node == 0:
            nodes[0][1] = new
        elif side_left:
            nodes[node][1] = new
        else:
            nodes[node][2] = new
    return [tuple(n) for n in nodes]


def find(nodes, key):
    node = 0
    child = nodes[0][1]
    while nodes[node][0] < nodes[child][0]:
        node = child
        child = nodes[child][2] if bit(key, nodes[child][0]) else nodes[child][1]
    return child - 1 if nodes[child][3] == key else -1
