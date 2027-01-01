#include "ve/ve.h"
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 4) return 2;
    VePlan plan = {0};
    char err[512] = {0};
    ve_copy(plan.input, sizeof(plan.input), argv[1]);
    ve_copy(plan.output, sizeof(plan.output), argv[2]);
    ve_copy(plan.vcodec, sizeof(plan.vcodec), argv[3]);
    plan.video = VE_TRANSCODE;
    plan.audio = VE_COPY;
    plan.crf = 23;
    int rc = ve_execute(&plan, NULL, NULL, err, sizeof(err));
    if (rc != 0) fprintf(stderr, "Export failed: %s\n", err);
    return rc == 0 ? 0 : 1;
}
