#include "far_records_3ds.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition);                             \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

// Verify far-pass record append, iteration order, and capacity enforcement
int main()
{
    uint8_t storage[64];
    PortFarRecords records = {storage, sizeof(storage), 0};
    const uint8_t first[] = {1, 2, 3};
    const uint32_t second = 0xa1b2c3d4u;
    CHECK(PortFarRecordsAppend(records, 7, first, sizeof(first)));
    CHECK(PortFarRecordsAppend(records, 9, &second, sizeof(second)));

    size_t cursor = 0;
    uint32_t tag = 0, bytes = 0;
    const void *data = NULL;
    CHECK(PortFarRecordsRead(records, &cursor, &tag, &data, &bytes));
    CHECK(tag == 7 && bytes == sizeof(first));
    CHECK(memcmp(data, first, sizeof(first)) == 0);
    CHECK(PortFarRecordsRead(records, &cursor, &tag, &data, &bytes));
    CHECK(tag == 9 && bytes == sizeof(second));
    CHECK(memcmp(data, &second, sizeof(second)) == 0);
    CHECK(!PortFarRecordsRead(records, &cursor, &tag, &data, &bytes));

    PortFarRecords full = {storage, 24, 0};
    const uint8_t payload[16] = {0};
    CHECK(PortFarRecordsAppend(full, 3, payload, sizeof(payload)));
    size_t used = full.used;
    CHECK(!PortFarRecordsAppend(full, 4, first, sizeof(first)));
    CHECK(full.used == used);
    cursor = 0;
    CHECK(PortFarRecordsRead(full, &cursor, &tag, &data, &bytes));
    CHECK(tag == 3 && bytes == sizeof(payload));
    CHECK(memcmp(data, payload, sizeof(payload)) == 0);
    CHECK(!PortFarRecordsRead(full, &cursor, &tag, &data, &bytes));

    PortFarRecordsReset(records);
    CHECK(records.used == 0);
    printf("far_records_3ds: ok\n");
    return 0;
}
