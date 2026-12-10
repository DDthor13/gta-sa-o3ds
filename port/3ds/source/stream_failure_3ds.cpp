#include "stream_failure_3ds.h"

#include <stdio.h>

#include "diagnostics_3ds.h"
#include "stream_counters_3ds.h"

#ifdef GTASA_3DS_COUNTERS
static PortStreamFailures failures;

void PortStreamConvertFailed(int index, int kind, int dictionary, bool dictionaryLoaded, const char *why,
                             const char *more)
{
    bool write;
    unsigned int count = PortStreamFailureNote(&failures, index, &write);
    if (!write)
        return;

    // task-8.47: superseded, without the path
    // char detail[96];
    // snprintf(detail, sizeof(detail), "index=%d kind=%d txd=%d txdLoaded=%d count=%u total=%u", index, kind, dictionary,
    //          dictionaryLoaded ? 1 : 0, count, failures.total);
    char detail[224];
    snprintf(detail, sizeof(detail), "index=%d kind=%d txd=%d txdLoaded=%d why=%s %s%scount=%u total=%u", index, kind,
             dictionary, dictionaryLoaded ? 1 : 0, why, more, more[0] ? " " : "", count, failures.total);
    PortDiagEvent("stream convert failed", detail);
}
#endif
