/* parser.c - المرحلة 2: التحليل النحوي (Parser)
 *
 * Recursive descent: دالة لكل nonterminal في الجرامر ، وبنختار الـ production من التوكن الجاي (LL(1)).
 * وهو شغال بيعمل 3 حاجات مع بعض:
 *   1) الاشتقاق الأيسر LMD بطريقة الـ top-down parser بتاع Lec 4,5: جدول Stack / Input / Action
 *      Predict = نبدّل أول nonterminal بالـ production ، Match = أول رمز terminal زي التوكن الجاي فنشيلهم هما الاتنين
 *   2) شجرة التحليل (parse tree)
 *   3) الـ AST اللي المرحلة الدلالية وتوليد الكود هيستخدموه
 * أول خطأ نحوي بيوقّف التحليل: بنرجع لـ parse() على طول بـ longjmp (زي throw/catch).
 *
 * اتفاق بسيط: الـ nonterminal بيبدأ بحرف كابيتال (Stmt) ، والـ terminal حروف صغيرة أو علامة (id , ;)
 */
#include <assert.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>
#include "compiler.h"

Error syntax_errors[MAX_ERRORS]; int nsyntax_errors;

/* ---------------- الجرامر (CFG) ---------------- */
/* production رقم p:  G[p].lhs → G[p].rhs   (rhs فاضي = ε). نفس الترقيم اللي في التقرير */
typedef struct {
    const char *lhs;
    const char *rhs[10];
} Production;

static const Production G[] = {
    {"",           {NULL}},                                    /* P0 مش مستخدم: عشان الترقيم يبدأ من 1 */
    {"Program",    {"StmtList"}},                              /* P1 */
    {"StmtList",   {"Stmt", "StmtList"}},                      /* P2 */
    {"StmtList",   {NULL}},                                    /* P3   ε */
    {"Stmt",       {"Decl"}},                                  /* P4 */
    {"Stmt",       {"Assign", ";"}},                           /* P5 */
    {"Stmt",       {"ForStmt"}},                               /* P6 */
    {"Stmt",       {"WhileStmt"}},                             /* P7 */
    {"Stmt",       {"IfStmt"}},                                /* P8 */
    {"Stmt",       {"Block"}},                                 /* P9 */
    {"Decl",       {"Type", "id", "Init", "DeclTail", ";"}},   /* P10 */
    {"Init",       {"=", "Expr"}},                             /* P11 */
    {"Init",       {NULL}},                                    /* P12  ε */
    {"DeclTail",   {",", "id", "Init", "DeclTail"}},           /* P13 */
    {"DeclTail",   {NULL}},                                    /* P14  ε */
    {"Type",       {"int"}},                                   /* P15 */
    {"Type",       {"float"}},                                 /* P16 */
    {"Assign",     {"id", "AssignTail"}},                      /* P17 */
    {"AssignTail", {"=", "Expr"}},                             /* P18 */
    {"AssignTail", {"++"}},                                    /* P19 */
    {"AssignTail", {"--"}},                                    /* P20 */
    {"ForStmt",    {"for", "(", "ForInit", ";", "Expr", ";", "Assign", ")", "Stmt"}},   /* P21 */
    {"ForInit",    {"Type", "id", "=", "Expr"}},               /* P22 */
    {"ForInit",    {"Assign"}},                                /* P23 */
    {"WhileStmt",  {"while", "(", "Expr", ")", "Stmt"}},       /* P24 */
    {"IfStmt",     {"if", "(", "Expr", ")", "Stmt", "ElsePart"}},   /* P25 */
    {"ElsePart",   {"else", "Stmt"}},                          /* P26 */
    {"ElsePart",   {NULL}},                                    /* P27  ε */
    {"Block",      {"{", "StmtList", "}"}},                    /* P28 */
    {"Expr",       {"Arith", "RelTail"}},                      /* P29 */
    {"RelTail",    {"relop", "Arith"}},                        /* P30 */
    {"RelTail",    {NULL}},                                    /* P31  ε */
    {"Arith",      {"Term", "Arith'"}},                        /* P32 */
    {"Arith'",     {"+", "Term", "Arith'"}},                   /* P33 */
    {"Arith'",     {"-", "Term", "Arith'"}},                   /* P34 */
    {"Arith'",     {NULL}},                                    /* P35  ε */
    {"Term",       {"Factor", "Term'"}},                       /* P36 */
    {"Term'",      {"*", "Factor", "Term'"}},                  /* P37 */
    {"Term'",      {"/", "Factor", "Term'"}},                  /* P38 */
    {"Term'",      {"%", "Factor", "Term'"}},                  /* P39 */
    {"Term'",      {NULL}},                                    /* P40  ε */
    {"Factor",     {"(", "Expr", ")"}},                        /* P41 */
    {"Factor",     {"id"}},                                    /* P42 */
    {"Factor",     {"int_const"}},                             /* P43 */
    {"Factor",     {"float_const"}},                           /* P44 */
    {"Factor",     {"-", "Factor"}},                           /* P45 */
};
#define NPROD 45

static int is_nonterminal(const char *sym) { return sym[0] >= 'A' && sym[0] <= 'Z'; }

/* نص الـ production: "Decl → Type id Init DeclTail ;" */
static void production_text(int p, char *buf)
{
    sprintf(buf, "%s →", G[p].lhs);
    if (G[p].rhs[0] == NULL) strcat(buf, " ε");
    for (int k = 0; G[p].rhs[k]; k++) {
        strcat(buf, " ");
        strcat(buf, G[p].rhs[k]);
    }
}


/* ---------------- شجرة التحليل والـ sentential form ---------------- */
typedef struct {
    const char *sym;          /* الرمز: Decl أو id أو ; */
    char lexeme[NAME_LEN];    /* للـ terminal بعد الـ match: النص الحقيقي (width أو 5) */
    int kids[10], nkids;
} Node;

static Node tree[MAX_NODES]; static int nnodes;   /* tree[0] = Program = الجذر */
static int form[MAX_NODES];  static int nform;    /* الـ sentential form الحالية (أرقام عُقد من الشجرة) */
static int matched;          /* كام رمز من أول الـ form بقى terminal اتعمله match */
static int nsteps, nmatches, nrows;   /* عدد الـ Predict ، والـ Match ، وصفوف الجدول */
#define STACK_W 56           /* ponytail: عرض ثابت؛ الـ stack الأطول (loops جوه بعض) بيزق باقي السطر بتاعه بس */
#define INPUT_W 26           /* عرض عمود الـ input: بنعرض أول كام توكن بس وبعدين ... */

static int cur;              /* رقم التوكن الجاي (lookahead) */
static jmp_buf on_error;     /* نقطة الرجوع لما يحصل خطأ نحوي */

static int new_node(const char *sym)
{
    if (nnodes >= MAX_NODES) too_big("parse tree nodes");
    tree[nnodes].sym = sym;
    tree[nnodes].lexeme[0] = '\0';
    tree[nnodes].nkids = 0;
    return nnodes++;
}

/* صف في جدول الـ LMD (زي Lec 4,5): الـ stack والـ input قبل الخطوة ، والخطوة نفسها.
 * الـ stack = الـ sentential form من غير الـ terminals اللي اتعملها match (اتشالوا خلاص) ، وأوله على الشمال */
static void print_row(const char *rule, const char *action)
{
    char stack[TEXT_LEN] = "", input[TEXT_LEN] = "";
    for (int k = matched; k < nform; k++) {
        const char *sym = tree[form[k]].sym;
        if (strlen(stack) + strlen(sym) + 6 > sizeof stack) { strcat(stack, " ..."); break; }
        if (stack[0]) strcat(stack, " ");
        strcat(stack, sym);
    }
    if (!stack[0]) strcpy(stack, "Empty");
    for (int k = cur; k < ntokens; k++) {                  /* آخر توكن هو EOF ونصه $ */
        if (strlen(input) + strlen(tokens[k].lexeme) + 5 > INPUT_W) { strcat(input, " ..."); break; }
        if (input[0]) strcat(input, " ");
        strcat(input, tokens[k].lexeme);
    }
    nrows++;
    fprintf(out, "%4d  %-5s ", nrows, rule);
    print_padded(stack, STACK_W);
    fprintf(out, "  ");
    print_padded(input, INPUT_W);
    fprintf(out, "  %s\n", action);
}

/* نطبّق production رقم p على أول nonterminal من الشمال (ده معنى LMD) */
static void apply(int p)
{
    int node = form[matched];                      /* أول رمز لسه ماتعملوش match */
    assert(same(tree[node].sym, G[p].lhs));        /* لازم يكون هو الـ lhs: كده متأكدين إنه leftmost */

    char rule[8], text[TEXT_LEN], action[TEXT_LEN + 8];
    sprintf(rule, "P%d", p);
    production_text(p, text);
    sprintf(action, "Predict %s", text);
    print_row(rule, action);                       /* Predict: نطبع الحالة قبل التبديل */

    /* 1) أولاد العقدة في الشجرة = رموز الـ rhs (أو ε لو فاضي) */
    int n = 0;
    while (G[p].rhs[n] != NULL) {
        tree[node].kids[n] = new_node(G[p].rhs[n]);
        n++;
    }
    tree[node].nkids = n;
    if (n == 0) {
        tree[node].kids[0] = new_node("ε");
        tree[node].nkids = 1;
    }

    /* 2) في الـ form: نشيل الرمز ونحط مكانه رموز الـ rhs (ε مابتتحطش) */
    memmove(&form[matched + n], &form[matched + 1], (nform - matched - 1) * sizeof(int));
    for (int k = 0; k < n; k++)
        form[matched + k] = tree[node].kids[k];
    nform += n - 1;

    nsteps++;
}

/* الـ terminal اللي التوكن بيمثله في الجرامر: id و int_const و relop ... أو النص نفسه (زي ; و for) */
static const char *terminal_of(const Token *t)
{
    if (same(t->type, "IDENTIFIER"))  return "id";
    if (same(t->type, "INT_CONST"))   return "int_const";
    if (same(t->type, "FLOAT_CONST")) return "float_const";
    if (same(t->type, "REL_OP"))      return "relop";
    if (same(t->type, "EOF"))         return "$";
    return t->lexeme;
}

/* هل التوكن الجاي هو الـ terminal ده؟ */
static int next_is(const char *term) { return same(terminal_of(&tokens[cur]), term); }

/* خطأ نحوي: نسجّله ونرجع لـ parse() على طول.
 * missing = 1 لما يكون فيه رمز ناقص (زي ;) ، فلو التوكن الجاي في سطر تاني نشاور بعد آخر توكن سليم زي gcc */
static void syntax_fail(const char *expected, int missing)
{
    Token *t = &tokens[cur];
    Token *prev = cur > 0 ? &tokens[cur - 1] : NULL;
    int at_eof = same(t->type, "EOF");
    char found[TEXT_LEN], hint[48] = "";

    if (at_eof) strcpy(found, "reached end of input");
    else snprintf(found, sizeof found, "found '%s' (%s)", t->lexeme, t->type);
    if (same(t->lexeme, "else") && same(t->type, "KEYWORD"))
        strcpy(hint, " - 'else' has no matching 'if'");

    if (missing && prev != NULL && t->line > prev->line) {
        char where[32] = "";
        if (!at_eof) sprintf(where, " on line %d", t->line);
        add_error(syntax_errors, &nsyntax_errors, "", prev->line, prev->col + (int)strlen(prev->lexeme),
                  "expected %s after '%s', but %s%s%s", expected, prev->lexeme, found, where, hint);
    } else
        add_error(syntax_errors, &nsyntax_errors, "", t->line, t->col,
                  "expected %s, but %s%s", expected, found, hint);
    longjmp(on_error, 1);
}

/* match: لازم التوكن الجاي يكون الـ terminal المطلوب ، وبعدين نعدّيه */
static Token *match(const char *term)
{
    if (!next_is(term)) {
        char expected[64];
        if      (same(term, "id"))          strcpy(expected, "an identifier");
        else if (same(term, "int_const"))   strcpy(expected, "an integer constant");
        else if (same(term, "float_const")) strcpy(expected, "a float constant");
        else if (same(term, "relop"))       strcpy(expected, "a relational operator");
        else sprintf(expected, "'%s'", term);
        syntax_fail(expected, 1);
    }
    int node = form[matched];
    assert(same(tree[node].sym, term));            /* الـ terminal ده هو أول رمز في الـ form */

    char action[2 * NAME_LEN + 16];                /* Match: أول رمز = التوكن الجاي ، فنشيلهم هما الاتنين */
    if (same(term, tokens[cur].lexeme)) sprintf(action, "Match %s", term);
    else sprintf(action, "Match %s (%s)", term, tokens[cur].lexeme);
    print_row("-", action);

    strcpy(tree[node].lexeme, tokens[cur].lexeme);
    matched++;
    nmatches++;
    return &tokens[cur++];
}

/* ---------------- الـ AST ---------------- */
static Ast pool[MAX_AST]; static int npool;

static Ast *new_ast(int kind, Token *tok)
{
    if (npool >= MAX_AST) too_big("AST nodes");
    Ast *a = &pool[npool++];
    memset(a, 0, sizeof *a);
    a->kind = kind;
    a->tok = tok;
    return a;
}

static Ast *binary(const char *op, Ast *left, Ast *right, Token *tok)
{
    Ast *b = new_ast(A_BIN, tok);
    strcpy(b->op, op);
    b->left = left;
    b->right = right;
    return b;
}

/* ---------------- دالة لكل nonterminal ---------------- */
static Ast *stmt(void);
static Ast *expr(void);

static int starts_stmt(void)
{
    return next_is("int") || next_is("float") || next_is("id") || next_is("for")
        || next_is("while") || next_is("if") || next_is("{");
}

/* StmtList → Stmt StmtList | ε     (الـ recursion بقت loop: نفس الـ productions بنفس الترتيب) */
static Ast *stmt_list(void)
{
    Ast *first = NULL, *last = NULL;
    while (starts_stmt()) {
        apply(2);
        Ast *s = stmt();                 /* ممكن تكون كذا تعريف ورا بعض: int a, b; */
        if (first == NULL) first = s; else last->next = s;
        last = s;
        while (last->next) last = last->next;
    }
    apply(3);
    return first;
}

/* Type → int | float */
static int type_name(void)
{
    if (next_is("int")) { apply(15); match("int"); return T_INT; }
    apply(16);
    match("float");
    return T_FLOAT;
}

/* Init → = Expr | ε */
static Ast *init(void)
{
    if (next_is("=")) {
        apply(11);
        match("=");
        return expr();
    }
    apply(12);
    return NULL;
}

/* Decl → Type id Init DeclTail ;      DeclTail → , id Init DeclTail | ε
 * كل متغير بيبقى A_DECL لوحده: int a, b = 4;  =  (a) ثم (b = 4) */
static Ast *decl(void)
{
    apply(10);
    int type = type_name();
    Ast *first = new_ast(A_DECL, match("id"));
    first->type = type;
    first->right = init();
    Ast *last = first;
    while (next_is(",")) {
        apply(13);
        match(",");
        last->next = new_ast(A_DECL, match("id"));
        last = last->next;
        last->type = type;
        last->right = init();
    }
    apply(14);
    match(";");
    return first;
}

/* Assign → id AssignTail      AssignTail → = Expr | ++ | --      (i++ معناها i = i + 1) */
static Ast *assign(void)
{
    apply(17);
    Token *target = match("id");
    Ast *a = new_ast(A_ASSIGN, target);
    if (next_is("=")) {
        apply(18);
        match("=");
        a->right = expr();
        return a;
    }
    if (next_is("++") || next_is("--")) {
        int plus = next_is("++");
        apply(plus ? 19 : 20);
        Token *op = match(plus ? "++" : "--");
        Ast *one = new_ast(A_NUM, op);
        one->type = T_INT;
        strcpy(one->value, "1");
        a->right = binary(plus ? "+" : "-", new_ast(A_VAR, target), one, op);
        return a;
    }
    char expected[TEXT_LEN];
    snprintf(expected, sizeof expected, "'=', '++' or '--' after '%s'", target->lexeme);
    syntax_fail(expected, 0);
    return NULL;
}

/* ForInit → Type id = Expr | Assign */
static Ast *for_init(void)
{
    if (next_is("int") || next_is("float")) {
        apply(22);
        int type = type_name();
        Ast *d = new_ast(A_DECL, match("id"));
        d->type = type;
        match("=");
        d->right = expr();
        return d;
    }
    if (next_is("id")) {
        apply(23);
        return assign();
    }
    syntax_fail("a declaration or assignment in the for-loop initialization", 0);
    return NULL;
}

/* ForStmt → for ( ForInit ; Expr ; Assign ) Stmt */
static Ast *for_stmt(void)
{
    apply(21);
    Ast *f = new_ast(A_FOR, match("for"));
    match("(");
    f->init = for_init();
    match(";");
    f->cond = expr();
    match(";");
    f->update = assign();
    match(")");
    f->body = stmt();
    return f;
}

/* WhileStmt → while ( Expr ) Stmt */
static Ast *while_stmt(void)
{
    apply(24);
    Ast *w = new_ast(A_WHILE, match("while"));
    match("(");
    w->cond = expr();
    match(")");
    w->body = stmt();
    return w;
}

/* IfStmt → if ( Expr ) Stmt ElsePart      ElsePart → else Stmt | ε
 * الـ dangling else: لو جه else بناخده على طول ، فبيتبع أقرب if (زي C) */
static Ast *if_stmt(void)
{
    apply(25);
    Ast *s = new_ast(A_IF, match("if"));
    match("(");
    s->cond = expr();
    match(")");
    s->body = stmt();
    if (next_is("else")) {
        apply(26);
        match("else");
        s->els = stmt();
    } else
        apply(27);
    return s;
}

/* Block → { StmtList } */
static Ast *block(void)
{
    apply(28);
    Ast *b = new_ast(A_BLOCK, match("{"));
    b->body = stmt_list();
    match("}");
    return b;
}

/* Stmt → Decl | Assign ; | ForStmt | WhileStmt | IfStmt | Block   (بنختار من التوكن الجاي) */
static Ast *stmt(void)
{
    if (next_is("int") || next_is("float")) { apply(4); return decl(); }
    if (next_is("id")) {
        apply(5);
        Ast *s = assign();
        match(";");
        return s;
    }
    if (next_is("for"))   { apply(6); return for_stmt(); }
    if (next_is("while")) { apply(7); return while_stmt(); }
    if (next_is("if"))    { apply(8); return if_stmt(); }
    if (next_is("{"))     { apply(9); return block(); }
    syntax_fail("a statement (declaration, assignment, for, while, if or '{')", 0);
    return NULL;
}

/* Factor → ( Expr ) | id | int_const | float_const | - Factor */
static Ast *factor(void)
{
    if (next_is("(")) {
        apply(41);
        match("(");
        Ast *e = expr();
        match(")");
        return e;
    }
    if (next_is("id")) {
        apply(42);
        return new_ast(A_VAR, match("id"));
    }
    if (next_is("int_const")) {
        apply(43);
        Ast *n = new_ast(A_NUM, match("int_const"));
        n->type = T_INT;
        snprintf(n->value, NAME_LEN, "%lld", strtoll(n->tok->lexeme, NULL, 10));   /* 007 -> 7 */
        return n;
    }
    if (next_is("float_const")) {
        apply(44);
        Ast *n = new_ast(A_NUM, match("float_const"));
        n->type = T_FLOAT;
        format_float(strtod(n->tok->lexeme, NULL), n->value);                       /* 2.50 -> 2.5 */
        return n;
    }
    if (next_is("-")) {
        apply(45);
        Ast *n = new_ast(A_NEG, match("-"));
        n->left = factor();
        return n;
    }
    syntax_fail("an expression (identifier, constant, '(' or '-')", 0);
    return NULL;
}

/* Term → Factor Term'      Term' → * Factor Term' | / Factor Term' | % Factor Term' | ε
 * الـ Term' بقت loop ، والـ AST بيطلع left-associative:  a - b - c = (a - b) - c */
static Ast *term(void)
{
    apply(36);
    Ast *node = factor();
    while (next_is("*") || next_is("/") || next_is("%")) {
        apply(next_is("*") ? 37 : next_is("/") ? 38 : 39);
        Token *op = match(tokens[cur].lexeme);
        Ast *right = factor();
        node = binary(op->lexeme, node, right, op);
    }
    apply(40);
    return node;
}

/* Arith → Term Arith'      Arith' → + Term Arith' | - Term Arith' | ε */
static Ast *arith(void)
{
    apply(32);
    Ast *node = term();
    while (next_is("+") || next_is("-")) {
        apply(next_is("+") ? 33 : 34);
        Token *op = match(tokens[cur].lexeme);
        Ast *right = term();
        node = binary(op->lexeme, node, right, op);
    }
    apply(35);
    return node;
}

/* Expr → Arith RelTail      RelTail → relop Arith | ε */
static Ast *expr(void)
{
    apply(29);
    Ast *left = arith();
    if (next_is("relop")) {
        apply(30);
        Token *op = match("relop");
        Ast *right = arith();
        return binary(op->lexeme, left, right, op);
    }
    apply(31);
    return left;
}

/* ---------------- البداية: Program → StmtList ---------------- */
Ast *parse(void)
{
    nnodes = nform = matched = nsteps = nmatches = nrows = cur = npool = nsyntax_errors = 0;
    form[nform++] = new_node("Program");          /* أول stack = رمز البداية */

    fprintf(out, "Top-down (LL) parser, like Lec 4,5:\n");
    fprintf(out, "  Predict: the first symbol of the stack is a nonterminal -> replace it with its production.\n");
    fprintf(out, "  Match:   the first symbol is a terminal equal to the next input token -> remove both.\n");
    fprintf(out, "  Accept:  the stack is empty and only $ is left in the input.\n\n");
    fprintf(out, "Step  Rule  ");
    print_padded("Parser Stack (first symbol on the left)", STACK_W);
    fprintf(out, "  ");
    print_padded("Input", INPUT_W);
    fprintf(out, "  Parser Action\n");

    if (setjmp(on_error) != 0) {                  /* رجعنا هنا من syntax_fail */
        print_row("-", "Error");                  /* الحالة اللي الـ parser وقف عندها */
        fprintf(out, "\nDerivation stopped by: ");
        print_error("SYNTAX", &syntax_errors[0]);
        return NULL;
    }

    apply(1);
    Ast *program = new_ast(A_BLOCK, NULL);        /* البرنامج كله = block كبير (الـ global scope) */
    program->body = stmt_list();
    if (!next_is("$"))
        syntax_fail("a statement or end of input", 0);

    print_row("-", "Accept");
    fprintf(out, "\nACCEPTED after %d steps (%d predict + %d match): "
                 "the token stream is derived from the start symbol Program.\n", nsteps + nmatches, nsteps, nmatches);
    return program;
}

/* ---------------- طباعة الشجر: الـ parse tree والـ syntax tree ----------------
 * الاتنين بيتحوّلوا الأول لشجرة عرض بسيطة (Shown) وبعدين دالة واحدة بتطبعها
 * بنفس شكل حل الـ Section:
 *     Stmt
 *     ├── Assign                       كل ابن في سطر بـ ├── أو └──
 *     │   └── ...
 *     └── ;
 * ولو العقدة ليها ابن واحد بس بنكمّل في نفس السطر بـ ──     (Factor ── id ── b)
 * الـ GUI بتقرا الشكل ده وترسمه من فوق لتحت زي المحاضرة. */
#define MAX_SHOWN (MAX_NODES + MAX_TOKENS)        /* عُقد الـ parse tree + ورقة لكل lexeme */

typedef struct {
    char label[NAME_LEN + 8];  /* اللي بيتكتب: Decl أو id أو b أو + أو "int a" */
    int kid, last_kid, next;   /* أول ابن ، آخر ابن ، والأخ اللي بعده (-1 = مفيش) */
} Shown;

static Shown shown[MAX_SHOWN]; static int nshown;

static int new_shown(const char *label)
{
    if (nshown >= MAX_SHOWN) too_big("tree nodes");
    Shown *s = &shown[nshown];
    snprintf(s->label, sizeof s->label, "%s", label);
    s->kid = s->last_kid = s->next = -1;
    return nshown++;
}

static void add_kid(int parent, int kid)          /* بيحط kid آخر واحد في أولاد parent */
{
    if (shown[parent].kid < 0) shown[parent].kid = kid;
    else shown[shown[parent].last_kid].next = kid;
    shown[parent].last_kid = kid;
}

static char prefix[6 * MAX_SHOWN + 1];   /* الخطوط اللي على الشمال (│ و مسافات) */

static void print_shown(int id, int last, int top)
{
    if (!top) fprintf(out, "%s%s", prefix, last ? "└── " : "├── ");
    fprintf(out, "%s", shown[id].label);
    while (shown[id].kid >= 0 && shown[shown[id].kid].next < 0) {   /* ابن واحد بس: نفس السطر */
        id = shown[id].kid;
        fprintf(out, " ── %s", shown[id].label);
    }
    fprintf(out, "\n");

    size_t len = strlen(prefix);
    if (!top) strcat(prefix, last ? "    " : "│   ");
    for (int k = shown[id].kid; k >= 0; k = shown[k].next)
        print_shown(k, shown[k].next < 0, 0);
    prefix[len] = '\0';
}

static void print_tree(int root)
{
    prefix[0] = '\0';
    print_shown(root, 1, 1);
}

/* ---- الـ parse tree: الجذر Program ، جوه nonterminals ، والأوراق terminals (المحاضرة 3) ----
 * الـ terminal زي id بيبان تحته النص الحقيقي بتاعه:  id ── b */
static int shown_from_parse(int id)
{
    Node *n = &tree[id];
    int me = new_shown(n->sym);
    if (n->lexeme[0] && !same(n->lexeme, n->sym))
        add_kid(me, new_shown(n->lexeme));
    for (int k = 0; k < n->nkids; k++)
        add_kid(me, shown_from_parse(n->kids[k]));
    return me;
}

void print_parse_tree(void)
{
    nshown = 0;
    print_tree(shown_from_parse(0));
}

/* ---- الـ syntax tree (AST): نسخة مختصرة من الـ parse tree (المحاضرة 3 و 6) ----
 * جوه = العمليات (= + * < for while if) ، والأوراق = المتغيرات والأرقام.
 * مافيهاش nonterminals ولا ; ولا أقواس.   مثال:  a = b + c * d;
 *     =
 *     ├── a
 *     └── +
 *         ├── b
 *         └── *
 *             ├── c
 *             └── d                                                   */
static int shown_from_ast(Ast *a);

static int with_kids(const char *label, Ast *x, Ast *y, Ast *z, Ast *w)   /* عقدة وأولادها (NULL = مفيش) */
{
    int me = new_shown(label);
    Ast *kids[4] = {x, y, z, w};
    for (int k = 0; k < 4; k++)
        if (kids[k]) add_kid(me, shown_from_ast(kids[k]));
    return me;
}

static int shown_list(const char *label, Ast *s)  /* قايمة جمل (block) = أولاد العقدة */
{
    int me = new_shown(label);
    for (; s; s = s->next) add_kid(me, shown_from_ast(s));
    return me;
}

static int assignment(const char *target, Ast *value)   /* =  وتحتها الهدف والقيمة */
{
    int me = new_shown("=");
    add_kid(me, new_shown(target));
    add_kid(me, shown_from_ast(value));
    return me;
}

static int shown_from_ast(Ast *a)
{
    char text[NAME_LEN + 8];
    switch (a->kind) {
    case A_NUM:    return new_shown(a->value);
    case A_VAR:    return new_shown(a->tok->lexeme);
    case A_NEG:    return with_kids("-", a->left, NULL, NULL, NULL);         /* سالب: ابن واحد */
    case A_BIN:    return with_kids(a->op, a->left, a->right, NULL, NULL);
    case A_ASSIGN: return assignment(a->tok->lexeme, a->right);              /* i++ بتبان i = i + 1 */
    case A_DECL:                                                             /* int a = 5 -> = (int a , 5) */
        snprintf(text, sizeof text, "%s %s", TYPE_NAME[a->type], a->tok->lexeme);
        return a->right ? assignment(text, a->right) : new_shown(text);      /* int a; -> ورقة بس */
    case A_FOR:    return with_kids("for", a->init, a->cond, a->update, a->body);
    case A_WHILE:  return with_kids("while", a->cond, a->body, NULL, NULL);
    case A_IF:     return with_kids(a->els ? "if-else" : "if", a->cond, a->body, a->els, NULL);
    default:       return shown_list("{ }", a->body);                        /* A_BLOCK */
    }
}

void print_syntax_tree(Ast *program)
{
    nshown = 0;
    print_tree(shown_list("Program", program->body));
}

/* ---------------- طباعة الجرامر G = (V, T, P, S) ---------------- */
static int add_unique(const char *list[], int n, const char *s)
{
    for (int k = 0; k < n; k++)
        if (same(list[k], s)) return n;
    list[n] = s;
    return n + 1;
}

void print_grammar(void)
{
    const char *nts[64], *ts[64];
    int nnt = 0, nt = 0;
    for (int p = 1; p <= NPROD; p++) {
        nnt = add_unique(nts, nnt, G[p].lhs);
        for (int k = 0; G[p].rhs[k]; k++)
            if (!is_nonterminal(G[p].rhs[k])) nt = add_unique(ts, nt, G[p].rhs[k]);
    }
    fprintf(out, "Start symbol: Program\n");
    fprintf(out, "Nonterminals (%d):", nnt);
    for (int k = 0; k < nnt; k++) fprintf(out, "%s %s", k ? "," : "", nts[k]);
    fprintf(out, "\nTerminals (%d):", nt);
    for (int k = 0; k < nt; k++) fprintf(out, " %s", ts[k]);
    fprintf(out, "\n\nProductions:\n");
    for (int p = 1; p <= NPROD; p++) {
        char rhs[TEXT_LEN] = "";
        for (int k = 0; G[p].rhs[k]; k++) {
            if (k) strcat(rhs, " ");
            strcat(rhs, G[p].rhs[k]);
        }
        char no[8];
        sprintf(no, "P%d", p);
        fprintf(out, "  %-4s %-10s → %s\n", no, G[p].lhs, rhs[0] ? rhs : "ε");
    }
}

/* ---------------- التعبير كنص (للرسايل) بأقل أقواس لازمة ---------------- */
static int precedence(const char *op)
{
    if (same(op, "+") || same(op, "-")) return 1;
    if (same(op, "*") || same(op, "/") || same(op, "%")) return 2;
    return 0;                                     /* المقارنات */
}

static void put(char *buf, const char *s) { strncat(buf, s, TEXT_LEN - strlen(buf) - 1); }

static void expr_text(Ast *e, int parent, int right_side, char *buf)
{
    if (e->kind == A_NUM) { put(buf, e->value); return; }
    if (e->kind == A_VAR) { put(buf, e->tok->lexeme); return; }
    if (e->kind == A_NEG) { put(buf, "-"); expr_text(e->left, 3, 0, buf); return; }
    int p = precedence(e->op);
    int paren = parent >= 0 && (p < parent || (right_side && p == parent));
    if (paren) put(buf, "(");
    expr_text(e->left, p, 0, buf);
    put(buf, " ");
    put(buf, e->op);
    put(buf, " ");
    expr_text(e->right, p, 1, buf);
    if (paren) put(buf, ")");
}

void expr_to_text(Ast *e, char *buf)
{
    buf[0] = '\0';
    expr_text(e, -1, 0, buf);
}
