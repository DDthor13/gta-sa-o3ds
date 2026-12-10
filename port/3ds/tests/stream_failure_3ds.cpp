#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "stream_failure_3ds.h"

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition);                             \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

int main()
{
    PortStreamFailures table;
    PortStreamFailuresReset(&table);
    bool write;

    // Powers of two write; the rest do not
    for (unsigned int expected = 1; expected <= 8; expected++) {
        CHECK(PortStreamFailureNote(&table, 10, &write) == expected);
        CHECK(write == ((expected & (expected - 1)) == 0));
    }
    CHECK(PortStreamFailureNote(&table, 20, &write) == 1);
    CHECK(write);
    CHECK(PortStreamFailureNote(&table, 10, &write) == 9);
    CHECK(!write);
    CHECK(table.total == 10);

    // New resources replace slots in order
    PortStreamFailuresReset(&table);
    for (int index = 0; index < PORT_STREAM_FAILURE_SLOTS; index++)
        CHECK(PortStreamFailureNote(&table, index, &write) == 1);
    CHECK(table.used == PORT_STREAM_FAILURE_SLOTS);
    CHECK(table.next == 0);
    CHECK(PortStreamFailureNote(&table, 16, &write) == 1);
    CHECK(table.index[0] == 16 && table.next == 1);
    CHECK(PortStreamFailureNote(&table, 17, &write) == 1);
    CHECK(table.index[1] == 17 && table.next == 2);
    CHECK(PortStreamFailureNote(&table, 0, &write) == 1);
    CHECK(write && table.index[2] == 0 && table.count[2] == 1);
    CHECK(table.total == 19);

    PortStreamFailures zero = {};
    PortStreamFailuresReset(&table);
    CHECK(memcmp(&table, &zero, sizeof(table)) == 0);
    printf("stream_failure_3ds: ok\n");
    return 0;
}
