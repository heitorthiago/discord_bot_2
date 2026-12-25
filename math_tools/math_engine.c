#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>

#define PI 3.14159265358979323846
#define EULER_E 2.71828182845904523536

static int enable_logs = 1;
void set_math_logs(int state) {
    enable_logs = state;
}

#define LOG(fmt, ...) do { \
    if (enable_logs) { \
        printf("[LOG][math_engine] " fmt "\n", ##__VA_ARGS__); \
        fflush(stdout); \
    } \
} while(0)

typedef struct {
    double r;
    double i;
} Complex;

typedef struct {
    Complex value;
    int error;
    char message[128];
} EvalResult;

static int is_nan_d(double x) {
    return x != x;
}

static int is_inf_d(double x) {
    return (x > 1e308) || (x < -1e308);
}

static double custom_fabs(double x) {
    return x < 0.0 ? -x : x;
}

static double custom_fmod(double x, double y) {
    long long quotient = (long long)(x / y);
    return x - (double)quotient * y;
}

static double custom_sqrt_real(double x) {
    if (x <= 0.0) return 0.0;
    double z = x;
    for (int i = 0; i < 30; i++) {
        double next_z = 0.5 * (z + x / z);
        if (custom_fabs(z - next_z) < 1e-15) break;
        z = next_z;
    }
    return z;
}

static double custom_atan(double x) {
    int sign = x < 0.0 ? -1 : 1;
    x = custom_fabs(x);
    int inv = 0;
    if (x > 1.0) { x = 1.0 / x; inv = 1; }

    int halves = 0;
    while (x > 0.1) {
        x = x / (1.0 + custom_sqrt_real(1.0 + x * x));
        halves++;
    }

    double sum = 0.0, term = x, x2 = x * x;
    for (int i = 1; i < 40; i += 2) {
        sum += term / (double)i;
        term = -term * x2;
        if (custom_fabs(term) < 1e-15) break;
    }

    while (halves > 0) {
        sum *= 2.0;
        halves--;
    }

    return sign * (inv ? (PI / 2.0 - sum) : sum);
}

static double custom_atan2(double y, double x) {
    if (x > 0.0) return custom_atan(y / x);
    if (x < 0.0 && y >= 0.0) return custom_atan(y / x) + PI;
    if (x < 0.0 && y < 0.0) return custom_atan(y / x) - PI;
    if (x == 0.0 && y > 0.0) return PI / 2.0;
    if (x == 0.0 && y < 0.0) return -PI / 2.0;
    return 0.0;
}

static double custom_ln_real(double x) {
    if (x <= 0.0) return 0.0;
    double result = 0.0;
    while (x >= EULER_E) { x /= EULER_E; result += 1.0; }
    while (x < (1.0 / EULER_E)) { x *= EULER_E; result -= 1.0; }
    double y = (x - 1.0) / (x + 1.0);
    double y2 = y * y;
    double term = y;
    double sum = 0.0;
    double divisor = 1.0;
    while (custom_fabs(term) > 1e-15) {
        sum += term / divisor;
        term *= y2;
        divisor += 2.0;
    }
    return result + 2.0 * sum;
}

static double custom_exp_real(double x) {
    int n = 0;
    while (custom_fabs(x) > 1.0) { x /= 2.0; n++; }
    double sum = 1.0;
    double term = 1.0;
    for (int i = 1; i < 60; i++) {
        term = term * x / (double)i;
        sum += term;
        if (custom_fabs(term) < 1e-15) break;
    }
    while (n > 0) { sum *= sum; n--; }
    return sum;
}

static double custom_sin_real(double x) {
    x = custom_fmod(x, 2.0 * PI);
    if (x > PI) x -= 2.0 * PI;
    else if (x < -PI) x += 2.0 * PI;
    double sum = x, term = x, x2 = x * x;
    for (int i = 1; i < 25; i++) {
        term = -term * x2 / ((2.0 * i) * (2.0 * i + 1.0));
        sum += term;
        if (custom_fabs(term) < 1e-15) break;
    }
    return sum;
}

static double custom_cos_real(double x) {
    x = custom_fmod(x, 2.0 * PI);
    if (x > PI) x -= 2.0 * PI;
    else if (x < -PI) x += 2.0 * PI;
    double sum = 1.0, term = 1.0, x2 = x * x;
    for (int i = 1; i < 25; i++) {
        term = -term * x2 / ((2.0 * i - 1.0) * (2.0 * i));
        sum += term;
        if (custom_fabs(term) < 1e-15) break;
    }
    return sum;
}

static double custom_sinh_real(double x) {
    return (custom_exp_real(x) - custom_exp_real(-x)) / 2.0;
}

static double custom_cosh_real(double x) {
    return (custom_exp_real(x) + custom_exp_real(-x)) / 2.0;
}

static Complex c_add(Complex a, Complex b) { return (Complex){a.r + b.r, a.i + b.i}; }
static Complex c_sub(Complex a, Complex b) { return (Complex){a.r - b.r, a.i - b.i}; }
static Complex c_mul(Complex a, Complex b) {
    return (Complex){a.r * b.r - a.i * b.i, a.r * b.i + a.i * b.r};
}

static int c_div_safe(Complex a, Complex b, Complex* out) {
    double den = b.r * b.r + b.i * b.i;
    if (den == 0.0) return 0;
    out->r = (a.r * b.r + a.i * b.i) / den;
    out->i = (a.i * b.r - a.r * b.i) / den;
    return 1;
}

static Complex c_sqrt(Complex x) {
    if (custom_fabs(x.i) < 1e-12) {
        if (x.r >= 0.0) return (Complex){custom_sqrt_real(x.r), 0.0};
        return (Complex){0.0, custom_sqrt_real(-x.r)};
    }
    double mod = custom_sqrt_real(x.r * x.r + x.i * x.i);
    double r = custom_sqrt_real((mod + x.r) / 2.0);
    double i = custom_sqrt_real((mod - x.r) / 2.0);
    if (x.i < 0.0) i = -i;
    return (Complex){r, i};
}

static int c_ln_safe(Complex x, Complex* out) {
    double mod = custom_sqrt_real(x.r * x.r + x.i * x.i);
    if (mod == 0.0) return 0;
    out->r = custom_ln_real(mod);
    out->i = custom_atan2(x.i, x.r);
    return 1;
}

static Complex c_exp(Complex x) {
    double er = custom_exp_real(x.r);
    return (Complex){er * custom_cos_real(x.i), er * custom_sin_real(x.i)};
}

static int c_pow_safe(Complex b, Complex e, Complex* out) {
    int base_zero = (custom_fabs(b.r) < 1e-15 && custom_fabs(b.i) < 1e-15);
    int exp_zero  = (custom_fabs(e.r) < 1e-15 && custom_fabs(e.i) < 1e-15);
    if (base_zero && exp_zero) {
        *out = (Complex){1.0, 0.0};
        return 1;
    }
    if (base_zero) {
        *out = (Complex){0.0, 0.0};
        return 1;
    }
    Complex ln_b;
    if (!c_ln_safe(b, &ln_b)) return 0;
    *out = c_exp(c_mul(e, ln_b));
    return 1;
}

static Complex c_sin(Complex x) {
    return (Complex){custom_sin_real(x.r) * custom_cosh_real(x.i), custom_cos_real(x.r) * custom_sinh_real(x.i)};
}
static Complex c_cos(Complex x) {
    return (Complex){custom_cos_real(x.r) * custom_cosh_real(x.i), -custom_sin_real(x.r) * custom_sinh_real(x.i)};
}
static int c_tan_safe(Complex x, Complex* out) { return c_div_safe(c_sin(x), c_cos(x), out); }
static Complex c_sinh(Complex x) {
    return (Complex){custom_sinh_real(x.r) * custom_cos_real(x.i), custom_cosh_real(x.r) * custom_sin_real(x.i)};
}
static Complex c_cosh(Complex x) {
    return (Complex){custom_cosh_real(x.r) * custom_cos_real(x.i), custom_sinh_real(x.r) * custom_sin_real(x.i)};
}
static int c_tanh_safe(Complex x, Complex* out) { return c_div_safe(c_sinh(x), c_cosh(x), out); }

static void set_error(EvalResult* res, const char* msg) {
    if (!res->error) {
        res->error = 1;
        snprintf(res->message, sizeof(res->message), "%s", msg);
        LOG("ERRO de avaliacao: %s", msg);
    }
}

static void skip_whitespace(const char** s) {
    while (**s && isspace((unsigned char)**s)) (*s)++;
}

static void to_lower_copy(const char* src, char* dst, size_t max_len) {
    size_t i = 0;
    while (src[i] && i + 1 < max_len) {
        dst[i] = (char)tolower((unsigned char)src[i]);
        i++;
    }
    dst[i] = '\0';
}

static int starts_implicit_mul(char c) {
    return isdigit((unsigned char)c) || isalpha((unsigned char)c) || c == '(';
}

static Complex parse_expression(const char** s, EvalResult* res);

static Complex parse_primary(const char** s, EvalResult* res) {
    skip_whitespace(s);
    if (res->error) return (Complex){0.0, 0.0};

    LOG("parse_primary() analisando: '%s'", *s);

    if (**s == '\0') {
        set_error(res, "Expressao incompleta");
        return (Complex){0.0, 0.0};
    }

    if (**s == 'i' && !isalpha((unsigned char)(*s)[1])) {
        (*s)++;
        return (Complex){0.0, 1.0};
    }

    if (isalpha((unsigned char)**s)) {
        char raw_ident[16];
        int len = 0;
        while (isalpha((unsigned char)**s) && len < 15) {
            raw_ident[len++] = **s;
            (*s)++;
        }
        raw_ident[len] = '\0';

        char ident[16];
        to_lower_copy(raw_ident, ident, sizeof(ident));

        skip_whitespace(s);
        if (**s == '(') {
            (*s)++;
            Complex arg1 = parse_expression(s, res);
            if (res->error) return (Complex){0.0, 0.0};
            skip_whitespace(s);

            if (strcmp(ident, "log") == 0 && **s == ',') {
                (*s)++;
                Complex arg2 = parse_expression(s, res);
                if (res->error) return (Complex){0.0, 0.0};
                skip_whitespace(s);
                if (**s != ')') {
                    set_error(res, "Esperado ')' apos segundo argumento de log");
                    return (Complex){0.0, 0.0};
                }
                (*s)++;

                Complex ln_base, ln_val, out = {0.0, 0.0};
                if (!c_ln_safe(arg1, &ln_base) || !c_ln_safe(arg2, &ln_val)) {
                    set_error(res, "Logaritmo indefinido para zero");
                    return out;
                }
                if (!c_div_safe(ln_val, ln_base, &out)) {
                    set_error(res, "Base do logaritmo invalida (ln(base) = 0)");
                    return out;
                }
                return out;
            }

            if (**s != ')') {
                set_error(res, "Esperado ')' apos argumento da funcao");
                return (Complex){0.0, 0.0};
            }
            (*s)++;

            Complex out = {0.0, 0.0};
            if (strcmp(ident, "ln") == 0) {
                if (!c_ln_safe(arg1, &out)) set_error(res, "Logaritmo indefinido para zero");
                return out;
            }
            if (strcmp(ident, "log") == 0) {
                Complex ln_arg, ln_10;
                if (!c_ln_safe(arg1, &ln_arg) || !c_ln_safe((Complex){10.0, 0.0}, &ln_10)) {
                    set_error(res, "Logaritmo indefinido para zero");
                    return out;
                }
                c_div_safe(ln_arg, ln_10, &out);
                return out;
            }
            if (strcmp(ident, "exp") == 0) return c_exp(arg1);
            if (strcmp(ident, "sqrt") == 0) return c_sqrt(arg1);
            if (strcmp(ident, "sin") == 0) return c_sin(arg1);
            if (strcmp(ident, "cos") == 0) return c_cos(arg1);
            if (strcmp(ident, "tan") == 0) {
                if (!c_tan_safe(arg1, &out)) set_error(res, "Tangente indefinida");
                return out;
            }
            if (strcmp(ident, "sinh") == 0) return c_sinh(arg1);
            if (strcmp(ident, "cosh") == 0) return c_cosh(arg1);
            if (strcmp(ident, "tanh") == 0) {
                if (!c_tanh_safe(arg1, &out)) set_error(res, "Tangente hiperbolica indefinida");
                return out;
            }

            set_error(res, "Funcao desconhecida");
            return out;
        }

        if (strcmp(ident, "log") == 0 && (isdigit((unsigned char)**s) || **s == '-' || **s == '+' || **s == 'e' || **s == 'p')) {
            Complex base = parse_primary(s, res);
            if (res->error) return (Complex){0.0, 0.0};
            skip_whitespace(s);
            Complex val = parse_primary(s, res);
            if (res->error) return (Complex){0.0, 0.0};

            Complex ln_base, ln_val, out = {0.0, 0.0};
            if (!c_ln_safe(base, &ln_base) || !c_ln_safe(val, &ln_val)) {
                set_error(res, "Logaritmo indefinido para zero");
                return out;
            }
            if (!c_div_safe(ln_val, ln_base, &out)) {
                set_error(res, "Base do logaritmo invalida (ln(base) = 0)");
                return out;
            }
            return out;
        }

        if (strcmp(ident, "e") == 0) return (Complex){EULER_E, 0.0};
        if (strcmp(ident, "pi") == 0) return (Complex){PI, 0.0};

        set_error(res, "Identificador ou chamada de funcao invalida");
        return (Complex){0.0, 0.0};
    }

    if (**s == '(') {
        (*s)++;
        Complex val = parse_expression(s, res);
        if (res->error) return (Complex){0.0, 0.0};
        skip_whitespace(s);
        if (**s != ')') {
            set_error(res, "Parenteses nao fechados");
            return (Complex){0.0, 0.0};
        }
        (*s)++;
        return val;
    }

    char* end_ptr;
    double val_r = strtod(*s, &end_ptr);
    if (*s != end_ptr) {
        *s = end_ptr;
        skip_whitespace(s);
        if (**s == 'i' && !isalpha((unsigned char)(*s)[1])) {
            (*s)++;
            return (Complex){0.0, val_r};
        }
        return (Complex){val_r, 0.0};
    }

    set_error(res, "Token inesperado na expressao");
    return (Complex){0.0, 0.0};
}

static Complex parse_power(const char** s, EvalResult* res) {
    Complex left = parse_primary(s, res);
    if (res->error) return left;

    while (1) {
        skip_whitespace(s);
        if (**s == '^') {
            (*s)++;
            Complex right = parse_power(s, res);
            if (res->error) return left;
            Complex out;
            if (!c_pow_safe(left, right, &out)) {
                set_error(res, "Potencia indefinida");
                return left;
            }
            left = out;
        } else if (starts_implicit_mul(**s)) {
            Complex right = parse_primary(s, res);
            if (res->error) return left;
            left = c_mul(left, right);
        } else {
            break;
        }
    }
    return left;
}

static Complex parse_factor(const char** s, EvalResult* res) {
    skip_whitespace(s);
    if (res->error) return (Complex){0.0, 0.0};

    if (**s == '-') {
        (*s)++;
        Complex val = parse_factor(s, res);
        return (Complex){-val.r, -val.i};
    }
    if (**s == '+') {
        (*s)++;
        return parse_factor(s, res);
    }
    return parse_power(s, res);
}

static Complex parse_term(const char** s, EvalResult* res) {
    Complex left = parse_factor(s, res);
    if (res->error) return left;

    while (1) {
        skip_whitespace(s);
        if (**s == '*') {
            (*s)++;
            Complex right = parse_factor(s, res);
            if (res->error) return left;
            left = c_mul(left, right);
        } else if (**s == '/') {
            (*s)++;
            Complex right = parse_factor(s, res);
            if (res->error) return left;
            Complex out;
            if (!c_div_safe(left, right, &out)) {
                set_error(res, "Divisao por zero");
                return left;
            }
            left = out;
        } else {
            break;
        }
    }
    return left;
}

static Complex parse_expression(const char** s, EvalResult* res) {
    Complex left = parse_term(s, res);
    if (res->error) return left;

    while (1) {
        skip_whitespace(s);
        if (**s == '+') {
            (*s)++;
            Complex right = parse_term(s, res);
            if (res->error) return left;
            left = c_add(left, right);
        } else if (**s == '-') {
            (*s)++;
            Complex right = parse_term(s, res);
            if (res->error) return left;
            left = c_sub(left, right);
        } else {
            break;
        }
    }
    return left;
}

static char result_buffer[256];

const char* evaluate_math_expression(const char* expression) {
    LOG("--- INICIANDO AVALIACAO ---");
    LOG("Expressao original: %s", expression ? expression : "(null)");

    if (!expression || *expression == '\0') {
        snprintf(result_buffer, sizeof(result_buffer), "Error: expressao vazia");
        return result_buffer;
    }

    EvalResult res = {{0.0, 0.0}, 0, ""};
    const char* ptr = expression;
    Complex c = parse_expression(&ptr, &res);

    skip_whitespace(&ptr);
    if (!res.error && *ptr != '\0') {
        set_error(&res, "Caracteres inesperados no final da expressao");
    }

    if (res.error) {
        snprintf(result_buffer, sizeof(result_buffer), "Error: %s", res.message);
        LOG("--- AVALIACAO FINALIZADA COM ERRO ---");
        return result_buffer;
    }

    if (is_nan_d(c.r) || is_nan_d(c.i) || is_inf_d(c.r) || is_inf_d(c.i)) {
        snprintf(result_buffer, sizeof(result_buffer), "Error: resultado fora do intervalo");
        return result_buffer;
    }

    if (custom_fabs(c.r) < 1e-12 && custom_fabs(c.i) < 1e-12) {
        snprintf(result_buffer, sizeof(result_buffer), "0");
    } else if (custom_fabs(c.i) < 1e-12) {
        snprintf(result_buffer, sizeof(result_buffer), "%.10g", c.r);
    } else if (custom_fabs(c.r) < 1e-12) {
        if (custom_fabs(c.i - 1.0) < 1e-12) snprintf(result_buffer, sizeof(result_buffer), "i");
        else if (custom_fabs(c.i + 1.0) < 1e-12) snprintf(result_buffer, sizeof(result_buffer), "-i");
        else snprintf(result_buffer, sizeof(result_buffer), "%.10gi", c.i);
    } else {
        if (c.i > 0.0) {
            if (custom_fabs(c.i - 1.0) < 1e-12) snprintf(result_buffer, sizeof(result_buffer), "%.10g + i", c.r);
            else snprintf(result_buffer, sizeof(result_buffer), "%.10g + %.10gi", c.r, c.i);
        } else {
            if (custom_fabs(c.i + 1.0) < 1e-12) snprintf(result_buffer, sizeof(result_buffer), "%.10g - i", c.r);
            else snprintf(result_buffer, sizeof(result_buffer), "%.10g - %.10gi", c.r, -c.i);
        }
    }

    LOG("--- AVALIACAO FINALIZADA ---");
    return result_buffer;
}

int main(void) {
    const char* expressions[] = {
        "log(e)",
        "log 3 3",
        "log(3, 3)",
        "log(2, 8)",
        "ln(e)",
        "sqrt(-4) + 2",
        "2i * (1 + i)",
        "sin(pi/2)",
        "0^0",
        "1/0"
    };

    int n = sizeof(expressions) / sizeof(expressions[0]);
    for (int i = 0; i < n; i++) {
        printf("Expr: %-18s = %s\n", expressions[i], evaluate_math_expression(expressions[i]));
    }
    return 0;
}
