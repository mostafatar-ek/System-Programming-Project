/* compiler.h - الحاجات المشتركة بين كل ملفات الكومبايلر
 *
 * CCS3202 Systems Programming - Assignment 12 (AAST)
 * Mostafa Tarek (241005529) - Amr Mohamed Rashad (241004991) - Fady Waseem (241004696)
 *
 * ترتيب المراحل (كل مرحلة في ملف لوحدها):
 *   lexer.c     المرحلة 1: يقسّم البرنامج لـ tokens ويعمل جدول الرموز
 *   parser.c    المرحلة 2: يتأكد من الجرامر ويطبع الاشتقاق الأيسر LMD وشجرة التحليل ويبني الـ AST
 *   semantic.c  المرحلة 3: الأنواع والـ scopes والأخطاء الدلالية
 *   codegen.c   بونص 4: كود الثلاث عناوين (3AC)
 *   optimizer.c بونص 5: تحسين الـ 3AC + مفسّر بيشغّل الـ 3AC عشان نتأكد إن التحسين صح
 *   main.c      بيشغّل المراحل بالترتيب ويطبع النتايج ،  tests.c  بيشغّل الـ 22 اختبار
 *
 * كل حاجة متخزنة في arrays ثابتة الحجم (من غير malloc) عشان الكود يفضل بسيط.
 */
#ifndef COMPILER_H
#define COMPILER_H

#include <stdio.h>

/* ---------------- الحدود (أكبر برنامج نقدر نشتغل عليه) ---------------- */
#define MAX_SRC      100000  /* حجم ملف البرنامج بالحروف */
#define MAX_TOKENS   10000
#define MAX_SYMBOLS  500     /* صفوف جدول الرموز */
#define MAX_LINES    50      /* كام سطر نسجّل لكل اسم في جدول الرموز */
#define MAX_ERRORS   100
#define MAX_NODES    50000   /* عُقد شجرة التحليل (parse tree) */
#define MAX_AST      10000   /* عُقد الـ AST */
#define MAX_QUADS    5000    /* تعليمات الـ 3AC */
#define MAX_LOG      2000    /* سطور سجل التحسينات */
#define MAX_VARS     MAX_QUADS  /* أسماء المفسّر (متغيرات + temps): كل اسم بيتكتب في تعليمة ، فمستحيل يزيدوا عن التعليمات */
#define NAME_LEN     64      /* أطول اسم أو ثابت */
#define TEXT_LEN     512     /* أطول رسالة أو سطر */

/* ---------------- الأنواع ---------------- */
enum { T_NONE, T_INT, T_FLOAT, T_BOOL, T_ERROR };   /* T_NONE = لسه ماتعرفش (بيتطبع "-") */
extern const char *TYPE_NAME[];                      /* {"-", "int", "float", "bool", "error"} */

/* ---------------- المرحلة 1: Token و Symbol ---------------- */
typedef struct {
    char type[16];          /* KEYWORD IDENTIFIER INT_CONST FLOAT_CONST ARITH_OP ASSIGN_OP INC_OP REL_OP DELIMITER EOF */
    char lexeme[NAME_LEN];  /* النص زي ما هو في البرنامج */
    int line, col;
} Token;

typedef struct {
    char name[NAME_LEN];
    int  type;              /* T_INT / T_FLOAT ، أو T_NONE لحد ما المحلل الدلالي يلاقي التعريف */
    char scope[24];         /* global أو block@4 أو for@8 */
    char declared[16];      /* مكان التعريف "سطر:عمود" */
    char ir_name[NAME_LEN]; /* الاسم في الـ 3AC (بيختلف بس لو فيه shadowing: x.1) */
    int  lines[MAX_LINES];  /* السطور اللي الـ scanner شاف فيها الاسم */
    int  nlines;
    int  more;              /* 1 لو ظهر في سطور أكتر من MAX_LINES (بنطبع "...") */
} Symbol;

/* خطأ من أي مرحلة: النوع (category) والرسالة والمكان */
typedef struct {
    char category[32];      /* INVALID_CHARACTER أو UNDECLARED_VARIABLE ... (فاضي في أخطاء الـ syntax) */
    char message[TEXT_LEN];
    int line, col;
} Error;

/* ---------------- المرحلة 2: الـ AST ---------------- */
enum { A_NUM, A_VAR, A_NEG, A_BIN,                       /* تعبيرات */
       A_DECL, A_ASSIGN, A_FOR, A_WHILE, A_IF, A_BLOCK }; /* جمل */

typedef struct Ast {
    int kind;
    Token *tok;              /* التوكن اللي بناخد منه السطر والعمود للأخطاء (في A_DECL/A_ASSIGN: اسم المتغير) */
    int type;                /* نوع التعبير ، أو النوع المعلن في A_DECL */
    char op[4];              /* A_BIN: + - * / % < > <= >= == != */
    char value[NAME_LEN];    /* A_NUM: القيمة زي ما هتتكتب في الـ 3AC (7 أو 2.5) */
    Symbol *sym;             /* A_VAR / A_DECL / A_ASSIGN: المتغير في جدول الرموز */
    struct Ast *left, *right;      /* A_BIN: المعاملين ، A_NEG: left ، A_DECL/A_ASSIGN: right = القيمة */
    struct Ast *init, *cond, *update;  /* for / while / if */
    struct Ast *body, *els;        /* جسم الـ loop أو الـ if أو الـ block ، و els = جزء الـ else */
    struct Ast *next;              /* الجملة اللي بعدها (كل قايمة جمل = linked list) */
} Ast;

/* ---------------- بونص: تعليمة 3AC (quadruple: op, arg1, arg2, result) ---------------- */
typedef struct {
    char op[12];            /* = + - * / % < > <= >= == != minus inttofloat label goto iffalse */
    char dst[NAME_LEN];     /* النتيجة ، أو اسم الـ label في label / goto / iffalse */
    char a[NAME_LEN];       /* المعامل الأول: متغير أو temp أو ثابت ("" لو مش موجود) */
    char b[NAME_LEN];       /* المعامل التاني */
} Quad;

/* قيم المتغيرات بعد تشغيل الـ 3AC في المفسّر */
typedef struct {
    int n;
    char name[MAX_VARS][NAME_LEN];
    char value[MAX_VARS][NAME_LEN];
} Values;

/* ---------------- main.c: أدوات صغيرة مشتركة ---------------- */
extern FILE *out;           /* كل الطباعة بتروح هنا: الشاشة ، أو ملف في وضع الاختبارات */
int  same(const char *a, const char *b);   /* هل النصين زي بعض؟ */
void add_error(Error *list, int *count, const char *category, int line, int col, const char *fmt, ...);
void print_error(const char *phase, const Error *e);
void print_padded(const char *text, int width);
void too_big(const char *what);
int  read_file(const char *path, char *buf);
const char *compile(const char *src, const char *name);  /* بيرجّع "" أو lexical / syntax / semantic */

/* ---------------- lexer.c ---------------- */
extern Token  tokens[MAX_TOKENS];     extern int ntokens;
extern Symbol symtab[MAX_SYMBOLS];    extern int nsymbols;
extern Error  lex_errors[MAX_ERRORS]; extern int nlex_errors;
void tokenize(const char *src);
Symbol *declare_symbol(const char *name, int type, const char *scope, int line, int col);

/* ---------------- parser.c ---------------- */
extern Error syntax_errors[MAX_ERRORS]; extern int nsyntax_errors;
Ast *parse(void);                       /* بيطبع خطوات الـ LMD وهو شغال؛ بيرجّع NULL لو فيه خطأ */
void print_parse_tree(void);
void print_syntax_tree(Ast *program);   /* الـ AST: العمليات جوه ، والمتغيرات والأرقام أوراق */
void print_grammar(void);
void expr_to_text(Ast *e, char *buf);   /* التعبير كنص: "a + b * 2" */

/* ---------------- semantic.c ---------------- */
extern Error sem_errors[MAX_ERRORS]; extern int nsem_errors;
void analyze(Ast *program);

/* ---------------- codegen.c ---------------- */
extern Quad tac[MAX_QUADS]; extern int ntac;
void generate(Ast *program);
void quad_to_text(const Quad *q, char *buf);
void print_code(const Quad *code, int n);
int  is_const(const char *s);
int  is_temp(const char *s);
void format_float(double v, char *buf);

/* ---------------- optimizer.c ---------------- */
extern Quad opt[MAX_QUADS]; extern int nopt;
extern char opt_log[MAX_LOG][TEXT_LEN]; extern int nlog;
void optimize(void);
int  run_tac(const Quad *code, int n, Values *vars);   /* 0 تمام ، 1 loop مابيخلصش ، 2 قسمة على صفر */
const char *find_value(const Values *vars, const char *name);
int  same_values(const Values *x, const Values *y);

#endif
