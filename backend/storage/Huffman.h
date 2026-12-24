#pragma once
#include <cstdint>
#include <cstring>
#include <queue>
#include <string>
#include <vector>
using namespace std;

// Huffman coding: common characters get short codes and rare ones get long codes.
// Compressed text = original size, frequency table, then the bits.
class Huffman {
    struct Node {
        uint32_t frequency;
        int symbol;  // -1 for a node inside the tree
        int left = -1, right = -1;
    };

    static void putNumber(string& out, uint32_t value) {
        char bytes[4];
        memcpy(bytes, &value, 4);
        out.append(bytes, 4);
    }

    static bool getNumber(const string& in, size_t& pos, uint32_t& value) {
        if (pos + 4 > in.size()) return false;
        memcpy(&value, in.data() + pos, 4);
        pos += 4;
        return true;
    }

    // Joins the two rarest nodes again and again until one tree is left. The root is the last node.
    static vector<Node> buildTree(const vector<uint32_t>& frequency) {
        vector<Node> tree;
        auto rarer = [&](int a, int b) {  // puts the rarest node on top of the heap
            if (tree[a].frequency != tree[b].frequency) return tree[a].frequency > tree[b].frequency;
            return a > b;
        };
        priority_queue<int, vector<int>, decltype(rarer)> heap(rarer);
        for (int s = 0; s < 256; s++) {
            if (frequency[s] == 0) continue;
            tree.push_back({frequency[s], s});
            heap.push((int)tree.size() - 1);
        }
        while (heap.size() > 1) {
            int a = heap.top();
            heap.pop();
            int b = heap.top();
            heap.pop();
            tree.push_back({tree[a].frequency + tree[b].frequency, -1, a, b});
            heap.push((int)tree.size() - 1);
        }
        return tree;
    }

    // Left adds a 0 to the code and right adds a 1.
    static void makeCodes(const vector<Node>& tree, int node, const string& code, vector<string>& codes) {
        if (tree[node].symbol != -1) {
            codes[tree[node].symbol] = code.empty() ? "0" : code;  // text with only one character
            return;
        }
        makeCodes(tree, tree[node].left, code + '0', codes);
        makeCodes(tree, tree[node].right, code + '1', codes);
    }

public:
    static string compress(const string& text) {
        vector<uint32_t> frequency(256, 0);
        for (unsigned char c : text) frequency[c]++;

        string out;
        putNumber(out, (uint32_t)text.size());
        if (text.empty()) return out;

        uint32_t used = 0;
        for (uint32_t f : frequency) used += f > 0;
        putNumber(out, used);
        for (int s = 0; s < 256; s++) {
            if (frequency[s] == 0) continue;
            out += (char)s;
            putNumber(out, frequency[s]);
        }

        vector<Node> tree = buildTree(frequency);
        vector<string> codes(256);
        makeCodes(tree, (int)tree.size() - 1, "", codes);

        unsigned char byte = 0;
        int bits = 0;
        for (unsigned char c : text) {
            for (char bit : codes[c]) {
                byte = (unsigned char)(byte << 1 | (bit == '1'));
                if (++bits == 8) {
                    out += (char)byte;
                    byte = 0;
                    bits = 0;
                }
            }
        }
        if (bits > 0) out += (char)(byte << (8 - bits));
        return out;
    }

    // Returns false if the data is damaged.
    static bool decompress(const string& data, string& text) {
        text.clear();
        size_t pos = 0;
        uint32_t size = 0, used = 0;
        if (!getNumber(data, pos, size)) return false;
        if (size == 0) return true;
        if (!getNumber(data, pos, used) || used == 0 || used > 256) return false;

        vector<uint32_t> frequency(256, 0);
        uint64_t total = 0;
        for (uint32_t i = 0; i < used; i++) {
            if (pos >= data.size()) return false;
            unsigned char symbol = (unsigned char)data[pos++];
            if (!getNumber(data, pos, frequency[symbol])) return false;
            total += frequency[symbol];
        }
        if (total != size) return false;

        vector<Node> tree = buildTree(frequency);
        int root = (int)tree.size() - 1, node = root;
        for (; pos < data.size(); pos++) {
            for (int bit = 7; bit >= 0; bit--) {
                if (tree[root].symbol == -1)
                    node = (data[pos] >> bit & 1) ? tree[node].right : tree[node].left;
                if (tree[node].symbol == -1) continue;
                text += (char)tree[node].symbol;
                if (text.size() == size) return true;
                node = root;
            }
        }
        return false;
    }
};