/* lexer.c - المرحلة 1: التحليل اللفظي (Scanner)
 *
 * بيمشي على البرنامج حرف حرف ويقسمه لـ tokens (زي خطوات الـ lexer في Lecture 3):
 *   - يتعرف على الكلمات المحجوزة (keywords) والأسماء (identifiers) والأرقام والعلامات
 *   - يعدّ السطور والأعمدة
 *   - يشيل المسافات والتعليقات
 *   - يبلّغ عن الحرف الغلط والرقم الغلط والتعليق اللي ماتقفلش ، ويكمّل بعدها عشان يطلّع كل الأخطاء
 *   - أي اسم يقابله يحطه في جدول الرموز (والمحلل الدلالي يكمّل نوعه بعدين)
 */
#include <string.h>
#include "compiler.h"

Token  tokens[MAX_TOKENS];     int ntokens;
Symbol symtab[MAX_SYMBOLS];    int nsymbols;
Error  lex_errors[MAX_ERRORS]; int nlex_errors;

static const char *KEYWORDS[] = {"int", "float", "for", "while", "if", "else"};

static const char *src;   /* البرنامج كله */
static int pos;           /* إحنا واقفين فين في البرنامج */
static int line;          /* رقم السطر الحالي */
static int line_start;    /* مكان أول حرف في السطر الحالي */

static int is_digit(char c)  { return c >= '0' && c <= '9'; }
static int is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }

/* رقم العمود (بيبدأ من 1). بنعدّ الحروف مش البايتات عشان الحروف العربي (UTF-8) تتحسب حرف واحد */
static int column(int at)
{
    int col = 1;
    for (int k = line_start; k < at; k++)
        if ((src[k] & 0xC0) != 0x80)      /* البايت اللي شكله 10xxxxxx تكملة لحرف قبله */
            col++;
    return col;
}

/* نعدّي حرف واحد ، ولو كان سطر جديد نحدّث رقم السطر */
static void advance(void)
{
    if (src[pos] == '\n') {
        line++;
        line_start = pos + 1;
    }
    pos++;
}

/* ---------------- جدول الرموز ---------------- */

static Symbol *new_symbol(const char *name)
{
    if (nsymbols >= MAX_SYMBOLS) too_big("names");
    Symbol *s = &symtab[nsymbols++];
    memset(s, 0, sizeof *s);
    strcpy(s->name, name);
    s->type = T_NONE;
    strcpy(s->scope, "-");
    strcpy(s->declared, "-");
    strcpy(s->ir_name, name);
    return s;
}

/* الـ scanner بيسجّل الاسم والسطر اللي ظهر فيه */
static void install_symbol(const char *name, int at_line)
{
    Symbol *s = NULL;
    for (int k = 0; k < nsymbols && s == NULL; k++)
        if (same(symtab[k].name, name)) s = &symtab[k];
    if (s == NULL) s = new_symbol(name);
    if (s->nlines == 0 || s->lines[s->nlines - 1] != at_line) {   /* السطر ده لسه مااتسجلش */
        if (s->nlines < MAX_LINES) s->lines[s->nlines++] = at_line;
        else s->more = 1;                                        /* المكان خلص: نعلّم إن فيه سطور تانية */
    }
}

/* المحلل الدلالي بينادي دي لما يلاقي تعريف (int x) عشان يكمّل بيانات الاسم في الجدول */
Symbol *declare_symbol(const char *name, int type, const char *scope, int at_line, int col)
{
    Symbol *row = NULL;
    int declared_before = 0;              /* كام مرة الاسم ده اتعرّف قبل كده (في scopes تانية) */
    for (int k = 0; k < nsymbols; k++) {
        if (!same(symtab[k].name, name)) continue;
        if (symtab[k].type != T_NONE) declared_before++;
        else if (row == NULL) row = &symtab[k];
    }
    if (row == NULL) {                    /* تعريف تاني لنفس الاسم في scope جوه (shadowing): ياخد صف جديد */
        row = new_symbol(name);
        row->lines[row->nlines++] = at_line;
    }
    row->type = type;
    snprintf(row->scope, sizeof row->scope, "%s", scope);
    snprintf(row->declared, sizeof row->declared, "%d:%d", at_line, col);
    if (declared_before == 0) snprintf(row->ir_name, NAME_LEN, "%s", name);
    else                      snprintf(row->ir_name, NAME_LEN, "%s.%d", name, declared_before);
    if (is_temp(name)) strcat(row->ir_name, "_");   /* متغير اسمه t1 مايتلخبطش مع الـ temp اللي اسمه t1 */
    return row;
}

/* ---------------- الـ tokens ---------------- */

/* نضيف token: نوعه ، والنص بتاعه = من start لحد pos */
static void add_token(const char *type, int start, int col)
{
    if (ntokens >= MAX_TOKENS - 1) too_big("tokens");   /* سايبين مكان لـ EOF */
    Token *t = &tokens[ntokens++];
    snprintf(t->type, sizeof t->type, "%s", type);
    snprintf(t->lexeme, NAME_LEN, "%.*s", pos - start, src + start);
    t->line = line;
    t->col = col;
}

/* رقم: 12 أو 3.14 ، وبنكتشف الأرقام الغلط: 3.14.15 و 12abc و 5. و .5 */
static void scan_number(int col)
{
    int start = pos, is_float = 0, bad = 0;
    if (src[pos] == '.') {                        /* .5 : رقم بيبدأ بنقطة */
        pos++;
        while (is_digit(src[pos])) pos++;
        bad = 1;
    } else {
        while (is_digit(src[pos])) pos++;         /* 12 */
        if (src[pos] == '.' && is_digit(src[pos + 1])) {   /* .75 */
            pos++;
            while (is_digit(src[pos])) pos++;
            is_float = 1;
        }
        if (src[pos] == '.') {                    /* نقطة زيادة: 3.14.15 أو 5. */
            pos++;
            while (is_digit(src[pos]) || src[pos] == '.') pos++;
            bad = 1;
        } else if (is_letter(src[pos])) {         /* حروف لازقة في الرقم: 12abc */
            while (is_letter(src[pos]) || is_digit(src[pos])) pos++;
            bad = 1;
        }
    }
    if (bad)
        add_error(lex_errors, &nlex_errors, "MALFORMED_NUMBER", line, col,
                  "malformed numeric constant '%.*s'", pos - start, src + start);
    else
        add_token(is_float ? "FLOAT_CONST" : "INT_CONST", start, col);
}

/* كلمة: لو من الكلمات المحجوزة تبقى KEYWORD ، غير كده IDENTIFIER وتدخل جدول الرموز */
static void scan_word(int col)
{
    int start = pos;
    while (is_letter(src[pos]) || is_digit(src[pos])) pos++;
    add_token("IDENTIFIER", start, col);
    Token *t = &tokens[ntokens - 1];
    for (int k = 0; k < 6; k++)
        if (same(t->lexeme, KEYWORDS[k])) {
            strcpy(t->type, "KEYWORD");
            return;
        }
    install_symbol(t->lexeme, line);
}

/* العلامات: ++ -- <= >= == != < > = + - * / % ; , ( ) { } ، وأي حاجة غيرهم تبقى حرف غلط */
static void scan_symbol(int col)
{
    int start = pos;
    char c = src[pos], n = src[pos + 1];
    const char *type;
    if ((c == '+' && n == '+') || (c == '-' && n == '-'))                { pos += 2; type = "INC_OP"; }
    else if ((c == '<' || c == '>' || c == '=' || c == '!') && n == '=') { pos += 2; type = "REL_OP"; }
    else if (c == '<' || c == '>')                                      { pos += 1; type = "REL_OP"; }
    else if (c == '=')                                                  { pos += 1; type = "ASSIGN_OP"; }
    else if (strchr("+-*/%", c))                                        { pos += 1; type = "ARITH_OP"; }
    else if (strchr(";,(){}", c))                                       { pos += 1; type = "DELIMITER"; }
    else {                                        /* حرف مش من اللغة: @ # $ ... */
        pos++;
        while ((src[pos] & 0xC0) == 0x80) pos++;  /* لو حرف UTF-8 (زي é) ناخده كله */
        add_error(lex_errors, &nlex_errors, "INVALID_CHARACTER", line, col,
                  "invalid character '%.*s'", pos - start, src + start);
        return;
    }
    add_token(type, start, col);
}

/* الدالة الرئيسية: بتقسم البرنامج كله لـ tokens وآخرهم EOF ($) */
void tokenize(const char *text)
{
    src = text;
    pos = 0;
    line = 1;
    line_start = 0;
    ntokens = nsymbols = nlex_errors = 0;

    while (src[pos] != '\0') {
        char c = src[pos], n = src[pos + 1];
        int col = column(pos);

        if (c == '/' && n == '*') {               /* تعليق من النوع  /-* ... *-/ */
            int start_line = line;
            pos += 2;
            while (src[pos] != '\0' && !(src[pos] == '*' && src[pos + 1] == '/')) advance();
            if (src[pos] == '\0')
                add_error(lex_errors, &nlex_errors, "UNTERMINATED_COMMENT", start_line, col,
                          "block comment starting here is never closed with */");
            else
                pos += 2;
        }
        else if (c == '/' && n == '/')            /* تعليق لآخر السطر */
            while (src[pos] != '\0' && src[pos] != '\n') pos++;
        else if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v')
            advance();                            /* مسافات: بنعدّيها */
        else if (is_digit(c) || (c == '.' && is_digit(n)))
            scan_number(col);
        else if (is_letter(c))
            scan_word(col);
        else
            scan_symbol(col);
    }

    /* آخر token دايمًا EOF ، ونكتبه $ زي المحاضرة */
    Token *t = &tokens[ntokens++];
    strcpy(t->type, "EOF");
    strcpy(t->lexeme, "$");
    t->line = line;
    t->col = column(pos);
}
