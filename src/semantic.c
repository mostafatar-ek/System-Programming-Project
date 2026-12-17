/* semantic.c - المرحلة 3: التحليل الدلالي (Semantic Analysis)
 *
 * بنلف على الـ AST ومعانا stack للـ scopes ، ونكمّل جدول الرموز (النوع والـ scope ومكان التعريف) ،
 * ونحدد نوع كل تعبير (annotated AST) ، ونطلّع الأخطاء دي (كلها بتتجمع ، مش بنقف عند أول واحد):
 *   R1 UNDECLARED_VARIABLE    متغير مستخدم من غير ما يتعرّف (والمتغير مش باين جوه القيمة الابتدائية بتاعته)
 *   R2 DUPLICATE_DECLARATION  نفس الاسم اتعرّف مرتين في نفس الـ scope (في scope جوه عادي = shadowing)
 *   R3 TYPE_MISMATCH          float في int ممنوع (narrowing) ، int في float مسموح ، ونتيجة مقارنة ماتتحطش في متغير
 *   R4 INVALID_OPERAND        % محتاجة int و int ، ونتيجة المقارنة (bool) ماتدخلش في حساب ولا مقارنة تانية ولا سالب
 *   R5 INVALID_CONDITION      شرط for / while / if لازم يكون مقارنة (bool)
 *   R6 DIVISION_BY_ZERO       قسمة (أو %) على الثابت 0
 * الأنواع: int مع int = int ، لو فيه float يبقى float (type promotion) ، والمقارنة = bool
 * الـ scopes: البرنامج كله global ، وكل { } وكل for بيفتحوا scope جديد
 */
#include <stdlib.h>
#include <string.h>
#include "compiler.h"

Error sem_errors[MAX_ERRORS]; int nsem_errors;

/* المتغيرات الباينة دلوقتي ، الأحدث في الآخر (stack). كل واحد معاه رقم الـ scope بتاعه */
static Symbol *visible[MAX_SYMBOLS];
static int visible_depth[MAX_SYMBOLS];
static int nvisible;

#define MAX_DEPTH 1000
static char scope_name[MAX_DEPTH][24];   /* scope_name[0] = "global" */
static int depth;                        /* رقم الـ scope الحالي */

static void push_scope(const char *kind, Token *tok)
{
    if (depth + 1 >= MAX_DEPTH) too_big("nested blocks");
    depth++;
    snprintf(scope_name[depth], sizeof scope_name[depth], "%s@%d", kind, tok->line);
}

static void pop_scope(void)
{
    while (nvisible > 0 && visible_depth[nvisible - 1] == depth)   /* متغيرات الـ scope ده مابقتش باينة */
        nvisible--;
    depth--;
}

/* تعريف متغير في الـ scope الحالي */
static Symbol *declare(Token *tok, int type)
{
    for (int k = nvisible - 1; k >= 0 && visible_depth[k] == depth; k--)
        if (same(visible[k]->name, tok->lexeme)) {              /* R2 */
            add_error(sem_errors, &nsem_errors, "DUPLICATE_DECLARATION", tok->line, tok->col,
                      "'%s' is already declared in scope '%s' (at %s)",
                      tok->lexeme, scope_name[depth], visible[k]->declared);
            return visible[k];
        }
    if (nvisible >= MAX_SYMBOLS) too_big("declarations");
    Symbol *s = declare_symbol(tok->lexeme, type, scope_name[depth], tok->line, tok->col);
    visible[nvisible] = s;
    visible_depth[nvisible] = depth;
    nvisible++;
    return s;
}

/* ندوّر على المتغير من أقرب scope لأبعد واحد */
static Symbol *lookup(Token *tok)
{
    for (int k = nvisible - 1; k >= 0; k--)
        if (same(visible[k]->name, tok->lexeme)) return visible[k];
    add_error(sem_errors, &nsem_errors, "UNDECLARED_VARIABLE", tok->line, tok->col,   /* R1 */
              "'%s' is used but has not been declared", tok->lexeme);
    return NULL;
}

/* ---------------- التعبيرات: بترجّع T_INT أو T_FLOAT أو T_BOOL أو T_ERROR ---------------- */
static int expr_type(Ast *e);

static int is_relational(const char *op) { return strchr("<>=!", op[0]) != NULL; }

static int check_expr(Ast *e)
{
    char text[TEXT_LEN];
    if (e->kind == A_NUM) return e->type;
    if (e->kind == A_VAR) {
        e->sym = lookup(e->tok);                  /* نربط الـ id بصفه في جدول الرموز */
        return e->sym ? e->sym->type : T_ERROR;
    }
    if (e->kind == A_NEG) {
        int t = expr_type(e->left);
        if (t == T_BOOL) {                                       /* R4 */
            expr_to_text(e, text);
            add_error(sem_errors, &nsem_errors, "INVALID_OPERAND", e->tok->line, e->tok->col,
                      "unary '-' cannot take a boolean operand in '%s'", text);
            return T_ERROR;
        }
        return t;
    }

    /* A_BIN */
    int lt = expr_type(e->left), rt = expr_type(e->right);
    if (lt == T_ERROR || rt == T_ERROR) return T_ERROR;          /* الخطأ اتبلّغ قبل كده */
    expr_to_text(e, text);
    int line = e->tok->line, col = e->tok->col;

    if (is_relational(e->op)) {
        if (lt == T_BOOL || rt == T_BOOL) {                      /* R4 */
            add_error(sem_errors, &nsem_errors, "INVALID_OPERAND", line, col,
                      "relational operator '%s' cannot compare a boolean expression in '%s'", e->op, text);
            return T_ERROR;
        }
        return T_BOOL;
    }
    if (lt == T_BOOL || rt == T_BOOL) {                          /* R4 */
        add_error(sem_errors, &nsem_errors, "INVALID_OPERAND", line, col,
                  "arithmetic operator '%s' cannot take a boolean (relational) operand in '%s'", e->op, text);
        return T_ERROR;
    }
    if (same(e->op, "%") && (lt == T_FLOAT || rt == T_FLOAT)) {  /* R4 */
        add_error(sem_errors, &nsem_errors, "INVALID_OPERAND", line, col,
                  "operator '%%' requires int operands, but '%s' has a float operand", text);
        return T_ERROR;
    }
    if ((same(e->op, "/") || same(e->op, "%")) && e->right->kind == A_NUM
        && strtod(e->right->value, NULL) == 0)                   /* R6 */
        add_error(sem_errors, &nsem_errors, "DIVISION_BY_ZERO", line, col,
                  "division by constant zero in '%s'", text);
    return (lt == T_FLOAT || rt == T_FLOAT) ? T_FLOAT : T_INT;
}

/* بنحسب النوع ونكتبه على العقدة (annotated AST) عشان توليد الكود محتاجه */
static int expr_type(Ast *e)
{
    e->type = check_expr(e);
    return e->type;
}

/* أول توكن في التعبير (من الشمال): عشان مكان خطأ الشرط */
static Token *first_token(Ast *e)
{
    while (e->kind == A_BIN) e = e->left;
    return e->tok;
}

/* R3: هل ينفع نحط القيمة دي في متغير من النوع ده؟ */
static void check_assign(int target_type, Token *target, Ast *value)
{
    int t = expr_type(value);
    char text[TEXT_LEN];
    expr_to_text(value, text);
    if (t == T_BOOL)
        add_error(sem_errors, &nsem_errors, "TYPE_MISMATCH", target->line, target->col,
                  "cannot assign boolean (relational) expression '%s' to %s variable '%s'",
                  text, TYPE_NAME[target_type], target->lexeme);
    else if (target_type == T_INT && t == T_FLOAT)
        add_error(sem_errors, &nsem_errors, "TYPE_MISMATCH", target->line, target->col,
                  "cannot assign float expression '%s' to int variable '%s' (narrowing conversion)",
                  text, target->lexeme);
}

/* R5: الشرط لازم يكون مقارنة */
static void condition(Ast *e, const char *kind)
{
    int t = expr_type(e);
    if (t != T_BOOL && t != T_ERROR) {
        char text[TEXT_LEN];
        expr_to_text(e, text);
        Token *tok = first_token(e);
        add_error(sem_errors, &nsem_errors, "INVALID_CONDITION", tok->line, tok->col,
                  "%s condition '%s' has type %s; a relational (boolean) expression is required",
                  kind, text, TYPE_NAME[t]);
    }
}

/* ---------------- الجمل ---------------- */
static void stmt(Ast *s);

static void stmt_list(Ast *s)
{
    for (; s != NULL; s = s->next) stmt(s);
}

static void stmt(Ast *s)
{
    switch (s->kind) {
    case A_DECL:
        if (s->right) check_assign(s->type, s->tok, s->right);   /* قبل التعريف: int x = x; غلط */
        s->sym = declare(s->tok, s->type);
        break;
    case A_ASSIGN:
        s->sym = lookup(s->tok);
        if (s->sym) check_assign(s->sym->type, s->tok, s->right);
        else expr_type(s->right);                 /* نكمّل نفحص القيمة برضه */
        break;
    case A_BLOCK:
        push_scope("block", s->tok);
        stmt_list(s->body);
        pop_scope();
        break;
    case A_FOR:
        push_scope("for", s->tok);                /* المتغير المعرّف في الـ for باين جوه الـ for بس */
        stmt(s->init);
        condition(s->cond, "for");
        stmt(s->update);
        stmt_list(s->body);
        pop_scope();
        break;
    case A_WHILE:
        condition(s->cond, "while");
        stmt_list(s->body);
        break;
    case A_IF:
        condition(s->cond, "if");
        stmt_list(s->body);
        if (s->els) stmt_list(s->els);
        break;
    }
}

void analyze(Ast *program)
{
    nsem_errors = nvisible = depth = 0;
    strcpy(scope_name[0], "global");
    stmt_list(program->body);
}
