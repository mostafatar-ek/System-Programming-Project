/* main.c - البرنامج الرئيسي: بيشغّل المراحل بالترتيب ويطبع ناتج كل مرحلة
 *
 *   ./compiler FILE.c      يطبع كل المراحل للملف
 *   ./compiler -           يقرا البرنامج من الـ stdin (الواجهة بتستخدم دي)
 *   ./compiler --grammar   يطبع الجرامر
 *   ./compiler --test      يشغّل الـ 22 اختبار (من فولدر المشروع)
 *
 * الترتيب:  scanner -> parser (LMD + parse tree) -> semantic -> 3AC -> optimized 3AC
 * أي مرحلة فيها أخطاء بتوقّف اللي بعدها.
 */
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "compiler.h"

FILE *out;
const char *TYPE_NAME[] = {"-", "int", "float", "bool", "error"};

/* ---------------- أدوات صغيرة بتستخدمها كل الملفات ---------------- */

int same(const char *a, const char *b) { return strcmp(a, b) == 0; }

/* نضيف خطأ للقايمة: الرسالة بتتكتب زي printf بالظبط */
void add_error(Error *list, int *count, const char *category, int line, int col, const char *fmt, ...)
{
    if (*count >= MAX_ERRORS) return;
    Error *e = &list[(*count)++];
    snprintf(e->category, sizeof e->category, "%s", category);
    e->line = line;
    e->col = col;
    va_list args;
    va_start(args, fmt);
    vsnprintf(e->message, sizeof e->message, fmt, args);
    va_end(args);
}

/* [LEXICAL ERROR] INVALID_CHARACTER at line 3, col 11: invalid character '@' */
void print_error(const char *phase, const Error *e)
{
    fprintf(out, "[%s ERROR] %s%sat line %d, col %d: %s\n", phase, e->category,
            e->category[0] ? " " : "", e->line, e->col, e->message);
}

/* نطبع النص ونكمّله بمسافات لحد width حرف (بنعدّ الحروف مش البايتات عشان → و ε) */
void print_padded(const char *text, int width)
{
    int chars = 0;
    for (const char *c = text; *c; c++)
        if ((*c & 0xC0) != 0x80) chars++;
    fprintf(out, "%s%*s", text, width > chars ? width - chars : 0, "");
}

void too_big(const char *what)
{
    fprintf(stderr, "error: the program is too big for this simulator (too many %s)\n", what);
    exit(1);
}

/* نقرا الملف كله في buf. بيرجّع 0 لو تمام */
int read_file(const char *path, char *buf)
{
    FILE *f = same(path, "-") ? stdin : fopen(path, "rb");
    if (f == NULL) return 1;
    size_t n = fread(buf, 1, MAX_SRC, f);
    int too_long = (n == MAX_SRC);
    if (f != stdin) fclose(f);
    if (too_long) too_big("characters");
    buf[n] = '\0';
    return 0;
}

/* ---------------- طباعة كل مرحلة ---------------- */
static int nsections;

static void section(const char *title)
{
    const char *bar = "========================================================================";
    fprintf(out, "%s%s\n%s\n%s\n", nsections++ ? "\n" : "", bar, title, bar);
}

static void print_source(const char *src)
{
    int n = 1;
    while (*src) {
        const char *end = strchr(src, '\n');
        int len = end ? (int)(end - src) : (int)strlen(src);
        fprintf(out, "%3d | %.*s\n", n++, len, src);
        src += len + (end ? 1 : 0);
    }
}

static void print_tokens(void)
{
    fprintf(out, "   #  Line:Col  Token type   Lexeme\n");
    fprintf(out, "--------------------------------------------\n");
    for (int i = 0; i < ntokens; i++) {
        char where[16];
        sprintf(where, "%d:%d", tokens[i].line, tokens[i].col);
        fprintf(out, "%4d  %-9s %-12s %s\n", i + 1, where, tokens[i].type, tokens[i].lexeme);
    }
    fprintf(out, "\n%d tokens (including EOF).\n", ntokens);
}

static void print_symtab(const char *stopped_at)
{
    fprintf(out, "%-12s %-7s %-12s %-9s %-9s Lines seen by scanner\n", "Name", "Type", "Scope", "Declared", "3AC name");
    fprintf(out, "------------------------------------------------------------------------------\n");
    for (int i = 0; i < nsymbols; i++) {
        Symbol *s = &symtab[i];
        fprintf(out, "%-12s %-7s %-12s %-9s %-9s ", s->name, TYPE_NAME[s->type], s->scope, s->declared, s->ir_name);
        for (int k = 0; k < s->nlines; k++) fprintf(out, "%s%d", k ? ", " : "", s->lines[k]);
        fprintf(out, "%s\n", s->more ? ", ..." : "");
    }
    if (same(stopped_at, "lexical") || same(stopped_at, "syntax"))
        fprintf(out, "\nType/scope not filled: analysis stopped at the %s phase.\n", stopped_at);
}

static void print_errors(const char *phase, const Error *list, int n, const char *none)
{
    for (int i = 0; i < n; i++) {
        fprintf(out, "  ");
        print_error(phase, &list[i]);
    }
    if (n == 0) fprintf(out, "  %s\n", none);
}

static void print_diagnostics(const char *stopped_at)
{
    fprintf(out, "LEXICAL ERRORS\n");
    print_errors("LEXICAL", lex_errors, nlex_errors, "none");
    fprintf(out, "\nSYNTAX ERRORS\n");
    if (same(stopped_at, "lexical")) fprintf(out, "  not checked: fix the lexical errors first\n");
    else print_errors("SYNTAX", syntax_errors, nsyntax_errors, "none - the program is syntactically valid");
    fprintf(out, "\nSEMANTIC ERRORS\n");
    if (same(stopped_at, "lexical") || same(stopped_at, "syntax"))
        fprintf(out, "  not checked: fix the %s errors first\n", stopped_at);
    else print_errors("SEMANTIC", sem_errors, nsem_errors, "none - the program is semantically valid");
}

static void print_values(const Values *v)
{
    for (int i = 0; i < v->n; i++) fprintf(out, "%s%s = %s", i ? ", " : "", v->name[i], v->value[i]);
    fprintf(out, "\n");
}

/* الكود بعد التحسين ، وسجل التحسينات ، والتأكد إن المعنى ماتغيّرش */
static void print_optimized(void)
{
    print_code(opt, nopt);
    fprintf(out, "\n%d instructions before, %d after optimization.\n", ntac, nopt);
    fprintf(out, "\nOptimizations applied (in order):\n");
    for (int i = 0; i < nlog; i++) fprintf(out, "  %s\n", opt_log[i]);
    if (nlog == 0) fprintf(out, "  none - no optimization applies to this program\n");

    static Values before, after;
    int r1 = run_tac(tac, ntac, &before), r2 = run_tac(opt, nopt, &after);
    if (r1 == 1 || r2 == 1) {
        fprintf(out, "\nCheck skipped: 3AC execution exceeded the step limit (infinite loop?)\n");
    } else if (r1 == 2 || r2 == 2) {
        fprintf(out, "\nCheck skipped: the program divides by zero at run time.\n");
    } else {
        fprintf(out, "\nCheck: both versions were executed by a 3AC interpreter.\n");
        fprintf(out, "  final values before optimization: ");
        print_values(&before);
        fprintf(out, "  final values after optimization:  ");
        print_values(&after);
        fprintf(out, "  => %s\n", same_values(&before, &after) ? "IDENTICAL - meaning preserved"
                                                               : "DIFFERENT - optimizer bug!");
    }
}

/* ---------------- الكومبايلر كله ---------------- */
const char *compile(const char *src, const char *name)
{
    char title[TEXT_LEN];
    nsections = 0;
    snprintf(title, sizeof title, "SOURCE PROGRAM: %s", name);
    section(title);
    print_source(src);

    /* المرحلة 1 */
    tokenize(src);
    section("PHASE 1 - TOKEN STREAM");
    print_tokens();

    /* المرحلة 2: بتطبع خطوات الـ LMD وهي شغالة */
    Ast *program = NULL;
    nsyntax_errors = 0;
    section("PHASE 2 - LEFT-MOST DERIVATION");
    if (nlex_errors > 0) fprintf(out, "Not run: the scanner reported lexical errors.\n");
    else program = parse();

    section("PHASE 2 - PARSE TREE");
    if (program) print_parse_tree();
    else fprintf(out, "No parse tree: the program is not syntactically valid (see Diagnostics).\n");

    section("PHASE 2 - SYNTAX TREE (AST)");
    if (program) print_syntax_tree(program);
    else fprintf(out, "No syntax tree: the program is not syntactically valid (see Diagnostics).\n");

    /* المرحلة 3 */
    nsem_errors = 0;
    if (program) analyze(program);

    const char *stopped_at = nlex_errors ? "lexical" : !program ? "syntax" : nsem_errors ? "semantic" : "";

    section("PHASE 1/3 - SYMBOL TABLE");
    print_symtab(stopped_at);
    section("DIAGNOSTICS (lexical / syntax / semantic)");
    print_diagnostics(stopped_at);

    /* بونص 4 و 5: بس لو البرنامج سليم */
    section("BONUS PHASE 4 - THREE-ADDRESS CODE");
    ntac = nopt = nlog = 0;
    if (stopped_at[0]) {
        fprintf(out, "Not generated: the program has errors (see Diagnostics).\n");
    } else {
        generate(program);
        optimize();
        print_code(tac, ntac);
        fprintf(out, "\n%d instructions.\n", ntac);
    }
    section("BONUS PHASE 5 - OPTIMIZED THREE-ADDRESS CODE");
    if (stopped_at[0]) fprintf(out, "Not generated: the program has errors (see Diagnostics).\n");
    else print_optimized();

    section("RESULT");
    if      (same(stopped_at, "lexical"))  fprintf(out, "%d lexical error(s)\n", nlex_errors);
    else if (same(stopped_at, "syntax"))   fprintf(out, "syntax error\n");
    else if (same(stopped_at, "semantic")) fprintf(out, "%d semantic error(s)\n", nsem_errors);
    else fprintf(out, "compiled successfully (no lexical, syntax or semantic errors)\n");
    return stopped_at;
}

int run_tests(void);   /* في tests.c */

int main(int argc, char **argv)
{
    static char src[MAX_SRC + 1];
    out = stdout;
    if (argc < 2) {
        fprintf(stderr, "usage: %s FILE.c | - | --grammar | --test\n", argv[0]);
        return 2;
    }
    if (same(argv[1], "--grammar")) {
        print_grammar();
        return 0;
    }
    if (same(argv[1], "--test")) return run_tests();
    if (read_file(argv[1], src) != 0) {
        fprintf(stderr, "error: cannot read %s\n", argv[1]);
        return 1;
    }
    const char *stopped_at = compile(src, same(argv[1], "-") ? "(edited in the GUI)" : argv[1]);
    return stopped_at[0] ? 1 : 0;
}
