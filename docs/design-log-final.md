# Final Project Design Log
**Author:** Donovan Reyes · **P2 code used:** My Own · **P3 code used:** My Own
**Tools used:** Google Gemini, used for some debugging. I then used markdownlivepreview.com to write and preview this report.

## 1. LRU cache: why get and put are O(1)
The hash table finds cache entries by key, and a doubly linked list keeps entries in order by recent use. Suppose a `get` finds B between A and C, while H is the head. First, set `A.next = C` and `C.prev = A` to detach B, then set `B.prev = null`, `B.next = H`, `H.prev = B`, and `head = B`.

When a `put` adds a new key to a full cache, the tail T is the entry to evict. Erase its key from the table, and if P comes before T, set `P.next = null` and `tail = P`. If T was the only entry, set both head and tail to null. Delete T and count one eviction, add the new node N to the table, set `N.prev = null` and `N.next = head`, then point to the old head's `prev` at N. If the list is empty, set `tail = N`. Finally, set `head = N`. Each operation changes a fixed number of links. Hash lookup averages O(1), and resizing costs are spread over many inserts.

## 2. Heap and top_k
The min-heap keeps the best k items seen so far. Once it fills, its root is the smallest item worth keeping. Larger items replace the root, and every other item takes one comparison to discard. Sifting crosses at most log₂ k space. Poppint and reversing results puts the largest first. For 100,000 random integers and k = 10, the median of five runs was 0.0852 ms for `top_k` and 5.6366 ms for a full sort. Both returned the same ten values.

## 3. BST height
Inserting IDs 1-1,000 in order gives a plain BST a height of 1,000. Each new ID is larger than every existing ID, so it becomes the next right child. Finding the last ID takes 1,000 node visits. Shuffling the same IDs gives it a height of 25. With AVL rotations, the two heights are 10 and 12. Rotations preserve key order and keep the search path logarithmic.

| Operation | Plain BST height  | AVL height  | Plain BST (ms)  | AVL (ms)  |
|---|---:|---:|---:|---:|
| Insert 10,000 sequential IDs | 10,000  | 14  | 159.3773  | 0.9862  |
| Remove 5,000 in shuffled order  | 5,000 | 14  | 104.6718  | 0.7968  |

The time values are medians of five runs, where both versions updated node heights. The AVL rotated after insertions and removals.

## 4. Three colors in DFS
White means unseen, gray means it is on the current path, and black means it is finished. Suppose A requires B and C, and both require D. DFS finishes D while visiting B. When C reaches D, D is black, so it is done. Treating every node visited as a cycle rejects this graph. An edge to a gray node closes a cycle when it leads back to an ancestor or the node itself. Appending each finished skill gives the load order D, B, C, A.

## 5. Inverted index vs. linear scan
| Documents | Index (ms/query) | Linear (ms/query) |
|---|---|---|
| 100 | 0.000479  | 0.032492  |
| 1,000 | 0.002067  | 0.282864  |
| 5,000 | 0.007708  | 1.328307  |

The times average 24 2-word queries with k = 5. Both methods return identical IDs, and the scan reads every document for each query. You can see that longer lists cost more to search while the index looks up each word's list of matching documents.

## 6. Threat model
The default policy rejets unlisted programs and forbidden command patterns, and it asks for confirmation on selected programs and limits how many requests can pass per time window. An allowed interpreter such as Python can perform actions that a substring check can't recognize. The harness then records the final decision and simulates the command.

## 7. What I would design differently
If I were to design something differently, I would let `top_k` read directly from the skill index's score table. Currently, search copies every match into a vector, but an iterator interface would save that copy and preserve the ranking.
