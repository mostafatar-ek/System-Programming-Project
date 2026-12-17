/* codegen.c - بونص 4: توليد كود الثلاث عناوين (Three-Address Code)
 *
 * كل تعليمة (quadruple) فيها op و dst و a و b ، وكلهم نصوص:
 *     x = a          x = a op b          x = minus a          x = inttofloat a
 *     L1:            goto L1             ifFalse a goto L1
 * الـ temps اسمها t1, t2, ... والـ labels اسمها L1, L2, ...
 * مثال (Lecture 3):  a = b + c * d   =>   t1 = c * d ;  a = b + t1
 */
#include <stdlib.h>
#include <string.h>
#include "compiler.h"

Quad tac[MAX_QUADS]; int ntac;
static int ntemps, nlabels;

/* ---------------- أدوات مشتركة مع الـ optimizer ---------------- */

/* ثابت = بيبدأ برقم ، أو - وبعدها رقم (-5) */
int is_const(const char *s)
{
    return (s[0] >= '0' && s[0] <= '9') || (s[0] == '-' && s[1] >= '0' && s[1] <= '9');
}

/* temp = t وبعدها أرقام بس (t1, t12) */
int is_temp(const char *s)
{
    if (s[0] != 't' || s[1] == '\0') return 0;
    for (int k = 1; s[k]; k++)
        if (s[k] < '0' || s[k] > '9') return 0;
    return 1;
}

/* نكتب الـ float بأقصر شكل بيرجع لنفس القيمة ، وبنقطة عشان يبان إنه float:  2 -> 2.0 */
void format_float(double v, char *buf)
{
    for (int digits = 1; digits <= 17; digits++) {
        sprintf(buf, "%.*g", digits, v);
        if (strtod(buf, NULL) == v) break;
    }
    if (strpbrk(buf, ".en") == NULL) strcat(buf, ".0");
}

void quad_to_text(const Quad *q, char *buf)
{
    if      (same(q->op, "label"))   sprintf(buf, "%s:", q->dst);
    else if (same(q->op, "goto"))    sprintf(buf, "goto %s", q->dst);
    else if (same(q->op, "iffalse")) sprintf(buf, "ifFalse %s goto %s", q->a, q->dst);
    else if (same(q->op, "="))       sprintf(buf, "%s = %s", q->dst, q->a);
    else if (same(q->op, "minus") || same(q->op, "inttofloat"))
                                     sprintf(buf, "%s = %s %s", q->dst, q->op, q->a);
    else                             sprintf(buf, "%s = %s %s %s", q->dst, q->a, q->op, q->b);
}

void print_code(const Quad *code, int n)
{
    char text[TEXT_LEN];
    for (int i = 0; i < n; i++) {
        quad_to_text(&code[i], text);
        fprintf(out, "%s%s\n", same(code[i].op, "label") ? "" : "    ", text);   /* الـ labels من غير مسافة */
    }
}

/* ---------------- التوليد ---------------- */

static void emit(const char *op, const char *dst, const char *a, const char *b)
{
    if (ntac >= MAX_QUADS) too_big("3AC instructions");
    Quad *q = &tac[ntac++];
    snprintf(q->op, sizeof q->op, "%s", op);
    snprintf(q->dst, NAME_LEN, "%s", dst);
    snprintf(q->a, NAME_LEN, "%s", a);
    snprintf(q->b, NAME_LEN, "%s", b);
}

static void new_temp(char *buf)  { sprintf(buf, "t%d", ++ntemps); }
static void new_label(char *buf) { sprintf(buf, "L%d", ++nlabels); }

/* لو القيمة int والمطلوب float: الثابت يتكتب 5.0 ، والمتغير يتحول بتعليمة inttofloat */
static void convert(char *v, int from, int to)
{
    if (from != T_INT || to != T_FLOAT) return;
    if (is_const(v)) {
        format_float(strtod(v, NULL), v);
    } else {
        char t[NAME_LEN];
        new_temp(t);
        emit("inttofloat", t, v, "");
        strcpy(v, t);
    }
}

static void gen_operands(Ast *e, char *a, char *b);

/* بنولّد كود التعبير ، والنتيجة (اسم أو ثابت) بتتحط في result */
static void gen_expr(Ast *e, char *result)
{
    char a[NAME_LEN], b[NAME_LEN];
    if (e->kind == A_NUM) { strcpy(result, e->value); return; }
    if (e->kind == A_VAR) { strcpy(result, e->sym->ir_name); return; }
    if (e->kind == A_NEG) {
        gen_expr(e->left, a);
        new_temp(result);
        emit("minus", result, a, "");
        return;
    }
    gen_operands(e, a, b);                          /* A_BIN */
    new_temp(result);
    emit(e->op, result, a, b);
}

/* المعاملين بتوع عملية ، ولو واحد int والتاني float نحوّل الـ int لـ float */
static void gen_operands(Ast *e, char *a, char *b)
{
    gen_expr(e->left, a);
    gen_expr(e->right, b);
    if (e->left->type != e->right->type) {
        convert(a, e->left->type, T_FLOAT);
        convert(b, e->right->type, T_FLOAT);
    }
}

/* x = expr : لو آخر عملية من نفس نوع المتغير بنكتبها في المتغير على طول (من غير temp زيادة) */
static void gen_assign(Symbol *sym, Ast *e)
{
    char a[NAME_LEN], b[NAME_LEN];
    if (e->kind == A_BIN && e->type == sym->type) {
        gen_operands(e, a, b);
        emit(e->op, sym->ir_name, a, b);
    } else {
        gen_expr(e, a);
        convert(a, e->type, sym->type);
        emit("=", sym->ir_name, a, "");
    }
}

static void gen_stmt(Ast *s);

static void gen_list(Ast *s)
{
    for (; s != NULL; s = s->next) gen_stmt(s);
}

static void gen_stmt(Ast *s)
{
    char top[16], end[16], els[16], c[NAME_LEN];
    switch (s->kind) {
    case A_DECL:                                    /* تعريف من غير قيمة مابيطلعش كود */
        if (s->right) gen_assign(s->sym, s->right);
        break;
    case A_ASSIGN:
        gen_assign(s->sym, s->right);
        break;
    case A_BLOCK:
        gen_list(s->body);
        break;
    case A_FOR:     /* init ; Ltop: ifFalse cond goto Lend ; body ; update ; goto Ltop ; Lend: */
        gen_stmt(s->init);
        new_label(top);
        new_label(end);
        emit("label", top, "", "");
        gen_expr(s->cond, c);
        emit("iffalse", end, c, "");
        gen_list(s->body);
        gen_stmt(s->update);
        emit("goto", top, "", "");
        emit("label", end, "", "");
        break;
    case A_WHILE:   /* Ltop: ifFalse cond goto Lend ; body ; goto Ltop ; Lend: */
        new_label(top);
        new_label(end);
        emit("label", top, "", "");
        gen_expr(s->cond, c);
        emit("iffalse", end, c, "");
        gen_list(s->body);
        emit("goto", top, "", "");
        emit("label", end, "", "");
        break;
    case A_IF:
        gen_expr(s->cond, c);
        if (s->els == NULL) {   /* ifFalse cond goto Lend ; then ; Lend: */
            new_label(end);
            emit("iffalse", end, c, "");
            gen_list(s->body);
            emit("label", end, "", "");
        } else {                /* ifFalse cond goto Lelse ; then ; goto Lend ; Lelse: else ; Lend: */
            new_label(els);
            new_label(end);
            emit("iffalse", els, c, "");
            gen_list(s->body);
            emit("goto", end, "", "");
            emit("label", els, "", "");
            gen_list(s->els);
            emit("label", end, "", "");
        }
        break;
    }
}

void generate(Ast *program)
{
    ntac = ntemps = nlabels = 0;
    gen_list(program->body);
}
