#include "lookup_3ds.h"

#include <stdio.h>
#include <stdlib.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static const int SLOTS = 3000;
static bool used[SLOTS];
static uint32_t keys[SLOTS];

// CModelInfo::GetModelInfo's two scans
static int ModelScan(uint32_t key, int from)
{
    for (int i = from; i < SLOTS; i++)
        if (used[i] && keys[i] == key)
            return i;
    for (int i = from; i >= 0; i--)
        if (used[i] && keys[i] == key)
            return i;
    return -1;
}

// CTxdStore::FindTxdSlot's two scans
static int TxdScan(uint32_t key, int from)
{
    for (int i = from; i >= 0; i--)
        if (used[i] && keys[i] == key)
            return i;
    for (int i = from + 1; i < SLOTS; i++)
        if (used[i] && keys[i] == key)
            return i;
    return -1;
}

static void Fill(int table)
{
    CHECK(PortLookupWanted(table));
    CHECK(PortLookupStart(table, SLOTS));
    for (int i = 0; i < SLOTS; i++)
        if (used[i])
            PortLookupAdd(table, keys[i], i);
}

static int ModelFind(uint32_t key, int from)
{
    int below, above;
    PortLookupFind(PORT_LOOKUP_MODELS, key, from, &below, &above);
    return above >= 0 ? above : below;
}

static int TxdFind(uint32_t key, int from)
{
    int below, above;
    PortLookupFind(PORT_LOOKUP_TXDS, key, from, &below, &above);
    return below >= 0 ? below : above;
}

int main()
{
    srand(6103);
    // Few keys over many slots: repeats and gaps
    for (int i = 0; i < SLOTS; i++) {
        used[i] = rand() % 4 != 0;
        keys[i] = (uint32_t)(rand() % 900) * 0x9e3779b1u;
    }

    // Closed: nothing wanted, nothing ready, nothing added
    CHECK(!PortLookupWanted(PORT_LOOKUP_MODELS));
    CHECK(!PortLookupReady(PORT_LOOKUP_MODELS));
    CHECK(!PortLookupStart(PORT_LOOKUP_MODELS, SLOTS));

    PortLookupOpen(PORT_LOOKUP_MODELS);
    PortLookupOpen(PORT_LOOKUP_TXDS);
    Fill(PORT_LOOKUP_MODELS);
    Fill(PORT_LOOKUP_TXDS);
    CHECK(PortLookupReady(PORT_LOOKUP_MODELS));
    CHECK(!PortLookupWanted(PORT_LOOKUP_MODELS));

    // The scans' result for found and missing keys, any position
    int modelPosition = 0, txdPosition = 0;
    for (int n = 0; n < 20000; n++) {
        uint32_t key = (uint32_t)(rand() % 1000) * 0x9e3779b1u;
        int model = ModelScan(key, modelPosition);
        CHECK(ModelFind(key, modelPosition) == model);
        if (model >= 0)
            modelPosition = model;
        int txd = TxdScan(key, txdPosition);
        CHECK(TxdFind(key, txdPosition) == txd);
        if (txd >= 0)
            txdPosition = txd;
        if (n % 97 == 0) {
            modelPosition = rand() % SLOTS;
            txdPosition = rand() % SLOTS;
        }
    }

    // Adds keep it current
    for (int n = 0; n < 200; n++) {
        int slot = rand() % SLOTS;
        if (used[slot])
            continue;
        used[slot] = true;
        keys[slot] = (uint32_t)(rand() % 1000) * 0x9e3779b1u;
        PortLookupAdd(PORT_LOOKUP_TXDS, keys[slot], slot);
        int from = rand() % SLOTS;
        CHECK(TxdFind(keys[slot], from) == TxdScan(keys[slot], from));
    }

    // A drop empties it until filled again
    PortLookupDrop(PORT_LOOKUP_TXDS);
    CHECK(!PortLookupReady(PORT_LOOKUP_TXDS));
    CHECK(TxdFind(keys[0], 0) == -1);
    used[10] = false;
    Fill(PORT_LOOKUP_TXDS);
    for (int n = 0; n < 2000; n++) {
        uint32_t key = (uint32_t)(rand() % 1000) * 0x9e3779b1u;
        int from = rand() % SLOTS;
        CHECK(TxdFind(key, from) == TxdScan(key, from));
    }

    // Closed again: scans
    PortLookupClose(PORT_LOOKUP_MODELS);
    PortLookupClose(PORT_LOOKUP_TXDS);
    CHECK(!PortLookupReady(PORT_LOOKUP_MODELS));
    CHECK(!PortLookupWanted(PORT_LOOKUP_TXDS));

    if (failures)
        fprintf(stderr, "%d failures\n", failures);
    return failures ? 1 : 0;
}
