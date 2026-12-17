/*
 * getpagesize() for AmigaOS 4, which newlib does not provide: the MMU page
 * size exec reports.
 */
#include <unistd.h>

#include <exec/exectags.h>
#include <proto/exec.h>

int getpagesize(void) {
    uint32 size = 0;
    IExec->GetCPUInfoTags(GCIT_ExecPageSize, &size, TAG_DONE);
    return size != 0 ? (int)size : 4096;
}
