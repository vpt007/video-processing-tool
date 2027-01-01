/* Pure-C unit tests for ve_dsl.c, ve_ops.c, and ve_plan.c (no libav needed). */
/* Tests must execute their checks in Release builds too. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ve/ve.h"

static void test_parse_valid_script(void)
{
    const char *src =
        "# sample edit script\n"
        "in \"my clip.mp4\"\n"
        "out \"out_clip.mp4\"\n"
        "trim 00:00:05 1:05.5\n"
        "crop 1280 720 10 20\n"
        "volume 150%\n"
        "mono\n";
    VeScript s;
    char err[256] = {0};
    assert(ve_parse(src, &s, err, sizeof(err)));
    assert(strcmp(s.input, "my clip.mp4") == 0);
    assert(strcmp(s.output, "out_clip.mp4") == 0);
    assert(s.n_ops == 4);
    assert(s.ops[0].kind == VE_TRIM);
    assert(fabs(s.ops[0].u.trim.start - 5.0) < 1e-6);
    assert(fabs(s.ops[0].u.trim.end - 65.5) < 1e-6);
    assert(s.ops[1].kind == VE_CROP);
    assert(s.ops[2].kind == VE_VOLUME);
    assert(fabs(s.ops[2].u.volume.factor - 1.5) < 1e-6);
    assert(s.ops[3].kind == VE_MONO);

    VePlan p;
    assert(ve_plan(&s, &p, err, sizeof(err)));
    assert(!p.lossless);
    assert(p.video == VE_TRANSCODE);
    assert(p.audio == VE_TRANSCODE);
    assert(p.has_trim);
    ve_script_free(&s);
    printf("PASS: test_parse_valid_script\n");
}

static void test_plan_accurate_trim_mute(void)
{
    const char *src =
        "in \"a.mp4\"\n"
        "out \"b.mp4\"\n"
        "trim 2 10\n"
        "mute\n";
    VeScript s;
    VePlan p;
    char err[256] = {0};
    assert(ve_parse(src, &s, err, sizeof(err)));
    assert(ve_plan(&s, &p, err, sizeof(err)));
    assert(!p.lossless);
    assert(p.drop_all_audio);
    assert(p.video == VE_TRANSCODE);
    ve_script_free(&s);
    printf("PASS: test_plan_accurate_trim_mute\n");
}

static void test_parse_invalid_input(void)
{
    VeScript s;
    char err[256] = {0};
    assert(!ve_parse("unknown_verb 123\n", &s, err, sizeof(err)));
    assert(err[0] != '\0');
    ve_script_free(&s);
    printf("PASS: test_parse_invalid_input\n");
}

static void test_ve_copy_bounded(void)
{
    char buf[8];
    ve_copy(buf, sizeof(buf), "0123456789ABCDEF");
    assert(strlen(buf) == 7);
    assert(strcmp(buf, "0123456") == 0);
    printf("PASS: test_ve_copy_bounded\n");
}

int main(void)
{
    test_parse_valid_script();
    test_plan_accurate_trim_mute();
    test_parse_invalid_input();
    test_ve_copy_bounded();
    printf("All ve unit tests passed.\n");
    return 0;
}
