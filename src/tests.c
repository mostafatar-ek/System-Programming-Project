/* tests.c - بيشغّل الـ 22 برنامج اختبار ويتأكد إن كل واحد طلّع النتيجة المتوقعة
 *
 *   ./compiler --test        (أو make test) ، ولازم يتشغّل من فولدر المشروع
 *
 * لكل اختبار: المرحلة اللي المفروض توقّف البرنامج ، وإيه اللي نتأكد منه:
 *   ok       : قيم نهائية لبعض المتغيرات (بنشغّل الـ 3AC قبل وبعد التحسين ولازم يطلعوا زي بعض)
 *   lexical / semantic : أنواع الأخطاء بالظبط
 *   syntax   : "سطر:عمود" بتاع الخطأ
 * ناتج كل برنامج بيتكتب في tests/outputs/<name>.txt
 */
#include <string.h>
#include "compiler.h"

typedef struct {
    const char *file, *phase, *expect;
} Test;

static const Test TESTS[] = {
    {"valid/v1_declarations.c",           "ok",       "a=0 y=1.25"},
    {"valid/v2_for_loop.c",               "ok",       "sum=55 product=64"},
    {"valid/v3_mixed_types.c",            "ok",       "total=-28.75 avg=9.75 half=1.0"},
    {"valid/v4_optimization.c",           "ok",       "width=32 height=16 area=513 total=3"},
    {"valid/v5_while.c",                  "ok",       "root=7 digits=10 x=0"},
    {"valid/v6_if_else.c",                "ok",       "grade=2 bonus=5 t=2.5"},
    {"lexical/l1_invalid_char.c",         "lexical",  "INVALID_CHARACTER"},
    {"lexical/l2_malformed_number.c",     "lexical",  "MALFORMED_NUMBER"},
    {"lexical/l3_unterminated_comment.c", "lexical",  "UNTERMINATED_COMMENT"},
    {"syntax/s1_missing_semicolon.c",     "syntax",   "1:10"},
    {"syntax/s2_unmatched_paren.c",       "syntax",   "2:21"},
    {"syntax/s3_bad_for_header.c",        "syntax",   "2:11"},
    {"syntax/s4_missing_brace.c",         "syntax",   "3:15"},
    {"syntax/s5_while_missing_paren.c",   "syntax",   "2:7"},
    {"syntax/s6_else_without_if.c",       "syntax",   "3:1"},
    {"syntax/s7_missing_operand.c",       "syntax",   "2:9"},
    {"semantic/m1_undeclared.c",          "semantic", "UNDECLARED_VARIABLE"},
    {"semantic/m2_duplicate.c",           "semantic", "DUPLICATE_DECLARATION"},
    {"semantic/m3_type_mismatch.c",       "semantic", "TYPE_MISMATCH"},
    {"semantic/m4_invalid_operand.c",     "semantic", "INVALID_OPERAND DIVISION_BY_ZERO"},
    {"semantic/m5_for_condition.c",       "semantic", "INVALID_CONDITION"},
    {"semantic/m6_while_if_condition.c",  "semantic", "INVALID_CONDITION"},
};
#define NTESTS (int)(sizeof TESTS / sizeof TESTS[0])

/* التحسينات اللي بنقول في التقرير إننا عاملينها: لازم كل واحد يحصل في اختبار واحد على الأقل */
static const char *TECHNIQUES[] = {"constant propagation", "copy propagation", "common sub-expression",
                                   "constant folding", "algebraic simplification", "strength reduction",
                                   "dead-code elimination"};
#define NTECH 7

/* هل الكلمة word موجودة في list (كلمات بينها مسافة)؟ */
static int has_word(const char *list, const char *word)
{
    size_t len = strlen(word);
    for (const char *p = strstr(list, word); p; p = strstr(p + 1, word))
        if ((p == list || p[-1] == ' ') && (p[len] == ' ' || p[len] == '\0')) return 1;
    return 0;
}

/* أنواع الأخطاء اللي طلعت لازم تساوي expect بالظبط (من غير تكرار ، والترتيب مش مهم) */
static void check_categories(const Error *errs, int n, const char *expect, char *problem)
{
    char got[TEXT_LEN] = "";
    for (int i = 0; i < n; i++)
        if (!has_word(got, errs[i].category)) {
            if (got[0]) strcat(got, " ");
            strcat(got, errs[i].category);
        }
    int ok = 1;
    char copy[TEXT_LEN];
    strcpy(copy, expect);
    for (char *w = strtok(copy, " "); w; w = strtok(NULL, " ")) ok = ok && has_word(got, w);
    strcpy(copy, got);
    for (char *w = strtok(copy, " "); w; w = strtok(NULL, " ")) ok = ok && has_word(expect, w);
    if (!ok) sprintf(problem, "got {%s}, expected {%s}", got, expect);
}

/* البرنامج السليم: نشغّل الـ 3AC قبل وبعد التحسين ، ونقارن القيم المتوقعة (زي "sum=55") */
static void check_values(const char *expect, char *problem)
{
    static Values before, after;
    if (run_tac(tac, ntac, &before) != 0 || run_tac(opt, nopt, &after) != 0) {
        strcpy(problem, "the 3AC could not be executed");
        return;
    }
    if (!same_values(&before, &after)) {
        strcpy(problem, "optimization changed the result");
        return;
    }
    char copy[TEXT_LEN];
    strcpy(copy, expect);
    for (char *pair = strtok(copy, " "); pair; pair = strtok(NULL, " ")) {
        char *eq = strchr(pair, '=');
        *eq = '\0';
        const char *got = find_value(&before, pair);
        if (got == NULL || !same(got, eq + 1)) {
            sprintf(problem, "%s = %s, expected %s", pair, got ? got : "(missing)", eq + 1);
            return;
        }
    }
}

int run_tests(void)
{
    static char src[MAX_SRC + 1];
    int passed = 0, used[NTECH] = {0};

    for (int t = 0; t < NTESTS; t++) {
        const Test *test = &TESTS[t];
        char path[256], name[256], output[256], problem[TEXT_LEN] = "";
        sprintf(path, "tests/%s", test->file);
        if (read_file(path, src) != 0) {
            printf("FAIL  %-36s cannot read %s (run from the project folder)\n", test->file, path);
            continue;
        }

        /* الناتج كله يروح لملف tests/outputs/<name>.txt */
        strcpy(name, strrchr(test->file, '/') + 1);
        *strrchr(name, '.') = '\0';
        sprintf(output, "tests/outputs/%s.txt", name);
        FILE *f = fopen(output, "w");
        if (f) out = f;
        const char *stopped_at = compile(src, path);
        if (f) fclose(f);
        out = stdout;

        const char *phase = stopped_at[0] ? stopped_at : "ok";
        if (!same(phase, test->phase)) {
            sprintf(problem, "stopped at '%s', expected '%s'", phase, test->phase);
        } else if (same(phase, "lexical")) {
            check_categories(lex_errors, nlex_errors, test->expect, problem);
        } else if (same(phase, "semantic")) {
            check_categories(sem_errors, nsem_errors, test->expect, problem);
        } else if (same(phase, "syntax")) {
            char where[32];
            sprintf(where, "%d:%d", syntax_errors[0].line, syntax_errors[0].col);
            if (!same(where, test->expect)) sprintf(problem, "error at %s, expected %s", where, test->expect);
        } else {
            check_values(test->expect, problem);
        }

        for (int i = 0; i < nlog; i++)             /* أنهي تحسينات حصلت في الاختبار ده */
            for (int k = 0; k < NTECH; k++)
                if (strncmp(opt_log[i], TECHNIQUES[k], strlen(TECHNIQUES[k])) == 0) used[k] = 1;

        printf("%s  %-36s %s\n", problem[0] ? "FAIL" : "PASS", test->file,
               problem[0] ? problem : stopped_at[0] ? stopped_at : "compiled, 3AC verified");
        if (!problem[0]) passed++;
    }

    printf("\n%d/%d tests passed\nOptimizations demonstrated:\n", passed, NTESTS);
    int all_used = 1;
    for (int k = 0; k < NTECH; k++) {
        printf("  %-26s %s\n", TECHNIQUES[k], used[k] ? "yes" : "NO - never applied by any test");
        if (!used[k]) all_used = 0;
    }
    return (passed == NTESTS && all_used) ? 0 : 1;
}
