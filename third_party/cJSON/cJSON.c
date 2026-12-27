/* ============================================================================
 *  third_party/cJSON/cJSON.c
 *  ---------------------------------------------------------------------------
 *  Implementación del parser/serializador JSON de cJSON.h.
 *
 *  Decisiones de diseño:
 *
 *   1. Memoria: malloc/realloc/free directos. No hay hooks configurables
 *      (no son necesarios para este proyecto).
 *
 *   2. Parser: descenso recursivo sobre (data, len, pos). Acepta
 *      exactamente la gramática JSON (RFC 8259):
 *        - objetos {...} y arrays [...]
 *        - strings con escapes \" \\ \/ \b \f \n \r \t \uXXXX
 *        - numbers (enteros, decimales, notación científica)
 *        - true / false / null
 *        - whitespace: espacio, tab, \n, \r
 *
 *   3. Print: buffer dinámico que crece con realloc(). Dos modos:
 *        - cJSON_Print            : indentado (4 espacios), legible
 *        - cJSON_PrintUnformatted : compacto
 *
 *   4. Números: se imprimen como enteros si son exactos en el rango
 *      seguro de double (|d| <= 2^53); si no, con %.15g. Esto preserva
 *      los valores comunes como 0.75, 0.33, 1.0 → "0.75", "0.33", "1".
 *      Los NaN/Inf se imprimen como null (JSON no los soporta).
 *
 *   5. Strings: escape de ", \, <0x20, y caracteres de control como
 *      \b \f \n \r \t. Otros <0x20 se escapan como \uXXXX. Los caracteres
 *      UTF-8 multibyte se emiten tal cual (JSON lo permite).
 *
 *   6. Uso:
 *        cJSON *root = cJSON_Parse(text);
 *        cJSON *item = cJSON_GetObjectItemCaseSensitive(root, "x");
 *        ...
 *        char *out = cJSON_Print(root);
 *        free(out);
 *        cJSON_Delete(root);
 * ============================================================================
 */

#include "cJSON.h"

#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 *  Helpers internos
 * ============================================================================
 */

/* strdup portátil (no depende de POSIX). */
static char *cjson_strdup(const char *s)
{
    if (!s) return NULL;
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

/* Reserva un nodo con todos los campos a 0. */
static cJSON *cjson_new_node(void)
{
    cJSON *n = calloc(1, sizeof(*n));
    return n;
}

/* ============================================================================
 *  Buffer dinámico para impresión
 * ============================================================================
 */

typedef struct {
    char  *data;
    size_t len;
    size_t cap;
} printbuf;

static int pb_init(printbuf *b)
{
    b->cap  = 256;
    b->len  = 0;
    b->data = malloc(b->cap);
    if (!b->data) return 0;
    b->data[0] = '\0';
    return 1;
}

static int pb_reserve(printbuf *b, size_t extra)
{
    size_t need = b->len + extra + 1;
    if (need <= b->cap) return 1;

    size_t newcap = b->cap ? b->cap : 256;
    while (newcap < need) {
        if (newcap > SIZE_MAX / 2) { newcap = need; break; }
        newcap *= 2;
    }
    char *nd = realloc(b->data, newcap);
    if (!nd) return 0;
    b->data = nd;
    b->cap  = newcap;
    return 1;
}

static int pb_append(printbuf *b, const char *s, size_t n)
{
    if (!pb_reserve(b, n)) return 0;
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
    return 1;
}

static int pb_appendc(printbuf *b, char c)
{
    return pb_append(b, &c, 1);
}

static int pb_appends(printbuf *b, const char *s)
{
    return pb_append(b, s, strlen(s));
}

static int pb_indent(printbuf *b, int depth)
{
    for (int i = 0; i < depth * 4; ++i) {
        if (!pb_appendc(b, ' ')) return 0;
    }
    return 1;
}

/* ============================================================================
 *  Impresión de primitivos
 * ============================================================================
 */

static int print_string(printbuf *b, const char *s)
{
    if (!pb_appendc(b, '"')) return 0;

    if (s) {
        for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
            unsigned char c = *p;
            switch (c) {
                case '"':  if (!pb_appends(b, "\\\"")) return 0; break;
                case '\\': if (!pb_appends(b, "\\\\")) return 0; break;
                case '\b': if (!pb_appends(b, "\\b"))  return 0; break;
                case '\f': if (!pb_appends(b, "\\f"))  return 0; break;
                case '\n': if (!pb_appends(b, "\\n"))  return 0; break;
                case '\r': if (!pb_appends(b, "\\r"))  return 0; break;
                case '\t': if (!pb_appends(b, "\\t"))  return 0; break;
                default:
                    if (c < 0x20) {
                        char buf[8];
                        snprintf(buf, sizeof(buf), "\\u%04x", c);
                        if (!pb_appends(b, buf)) return 0;
                    } else {
                        if (!pb_appendc(b, (char)c)) return 0;
                    }
            }
        }
    }
    return pb_appendc(b, '"');
}

static int print_number(printbuf *b, double d)
{
    if (isnan(d) || isinf(d))
        return pb_appends(b, "null");

    /* Rango de enteros exactamente representables en double: |d| <= 2^53. */
    const double SAFE = 9007199254740992.0; /* 2^53 */
    char buf[64];

    if (d == (double)(long long)d && d >= -SAFE && d <= SAFE) {
        snprintf(buf, sizeof(buf), "%lld", (long long)d);
    } else {
        snprintf(buf, sizeof(buf), "%.15g", d);
    }
    return pb_appends(b, buf);
}

/* ============================================================================
 *  Impresión de valores (indentada y compacta)
 * ============================================================================
 */

static int print_value_indented(printbuf *b, const cJSON *item, int depth);

static int print_value_indented(printbuf *b, const cJSON *item, int depth)
{
    if (!item) return pb_appends(b, "null");

    switch (item->type & 0xFF) {
        case cJSON_NULL:   return pb_appends(b, "null");
        case cJSON_True:   return pb_appends(b, "true");
        case cJSON_False:  return pb_appends(b, "false");
        case cJSON_Number: return print_number(b, item->valuedouble);
        case cJSON_String: return print_string(b, item->valuestring);

        case cJSON_Array: {
            if (!pb_appendc(b, '[')) return 0;
            if (!item->child) return pb_appendc(b, ']');
            if (!pb_appendc(b, '\n')) return 0;

            for (const cJSON *c = item->child; c; c = c->next) {
                if (!pb_indent(b, depth + 1)) return 0;
                if (!print_value_indented(b, c, depth + 1)) return 0;
                if (c->next && !pb_appendc(b, ',')) return 0;
                if (!pb_appendc(b, '\n')) return 0;
            }
            if (!pb_indent(b, depth)) return 0;
            return pb_appendc(b, ']');
        }

        case cJSON_Object: {
            if (!pb_appendc(b, '{')) return 0;
            if (!item->child) return pb_appendc(b, '}');
            if (!pb_appendc(b, '\n')) return 0;

            for (const cJSON *c = item->child; c; c = c->next) {
                if (!pb_indent(b, depth + 1)) return 0;
                if (!print_string(b, c->string ? c->string : "")) return 0;
                if (!pb_appends(b, ": ")) return 0;
                if (!print_value_indented(b, c, depth + 1)) return 0;
                if (c->next && !pb_appendc(b, ',')) return 0;
                if (!pb_appendc(b, '\n')) return 0;
            }
            if (!pb_indent(b, depth)) return 0;
            return pb_appendc(b, '}');
        }

        default:
            return pb_appends(b, "null");
    }
}

static int print_value_compact(printbuf *b, const cJSON *item)
{
    if (!item) return pb_appends(b, "null");

    switch (item->type & 0xFF) {
        case cJSON_NULL:   return pb_appends(b, "null");
        case cJSON_True:   return pb_appends(b, "true");
        case cJSON_False:  return pb_appends(b, "false");
        case cJSON_Number: return print_number(b, item->valuedouble);
        case cJSON_String: return print_string(b, item->valuestring);

        case cJSON_Array: {
            if (!pb_appendc(b, '[')) return 0;
            for (const cJSON *c = item->child; c; c = c->next) {
                if (!print_value_compact(b, c)) return 0;
                if (c->next && !pb_appendc(b, ',')) return 0;
            }
            return pb_appendc(b, ']');
        }

        case cJSON_Object: {
            if (!pb_appendc(b, '{')) return 0;
            for (const cJSON *c = item->child; c; c = c->next) {
                if (!print_string(b, c->string ? c->string : "")) return 0;
                if (!pb_appendc(b, ':')) return 0;
                if (!print_value_compact(b, c)) return 0;
                if (c->next && !pb_appendc(b, ',')) return 0;
            }
            return pb_appendc(b, '}');
        }

        default:
            return pb_appends(b, "null");
    }
}

char *cJSON_Print(const cJSON *item)
{
    printbuf b;
    if (!pb_init(&b)) return NULL;
    if (!print_value_indented(&b, item, 0)) {
        free(b.data);
        return NULL;
    }
    return b.data;
}

char *cJSON_PrintUnformatted(const cJSON *item)
{
    printbuf b;
    if (!pb_init(&b)) return NULL;
    if (!print_value_compact(&b, item)) {
        free(b.data);
        return NULL;
    }
    return b.data;
}

/* ============================================================================
 *  Parser
 * ============================================================================
 */

typedef struct {
    const char *data;
    size_t      len;
    size_t      pos;
} parser_ctx;

static void skip_ws(parser_ctx *p)
{
    while (p->pos < p->len) {
        char c = p->data[p->pos];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
            p->pos++;
        else
            break;
    }
}

static cJSON *parse_value(parser_ctx *p);

/* Devuelve un nodo cJSON_String (valuestring = contenido) o NULL. */
static cJSON *parse_string(parser_ctx *p)
{
    if (p->pos >= p->len || p->data[p->pos] != '"') return NULL;
    p->pos++; /* saltar '"' */

    printbuf b;
    if (!pb_init(&b)) return NULL;

    while (p->pos < p->len) {
        unsigned char c = (unsigned char)p->data[p->pos++];

        if (c == '"') {
            cJSON *item = cjson_new_node();
            if (!item) { free(b.data); return NULL; }
            item->type        = cJSON_String;
            item->valuestring = b.data;   /* transferimos la propiedad */
            return item;
        }

        if (c == '\\') {
            if (p->pos >= p->len) { free(b.data); return NULL; }
            char esc = p->data[p->pos++];
            switch (esc) {
                case '"':  if (!pb_appendc(&b, '"'))  goto fail; break;
                case '\\': if (!pb_appendc(&b, '\\')) goto fail; break;
                case '/':  if (!pb_appendc(&b, '/'))  goto fail; break;
                case 'b':  if (!pb_appendc(&b, '\b')) goto fail; break;
                case 'f':  if (!pb_appendc(&b, '\f')) goto fail; break;
                case 'n':  if (!pb_appendc(&b, '\n')) goto fail; break;
                case 'r':  if (!pb_appendc(&b, '\r')) goto fail; break;
                case 't':  if (!pb_appendc(&b, '\t')) goto fail; break;
                case 'u': {
                    if (p->pos + 4 > p->len) goto fail;
                    unsigned int cp = 0;
                    for (int i = 0; i < 4; ++i) {
                        char h = p->data[p->pos++];
                        cp <<= 4;
                        if      (h >= '0' && h <= '9') cp |= (unsigned)(h - '0');
                        else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10);
                        else goto fail;
                    }
                    /* UTF-8 básico (sin surrogate pairs). */
                    if (cp < 0x80) {
                        if (!pb_appendc(&b, (char)cp)) goto fail;
                    } else if (cp < 0x800) {
                        if (!pb_appendc(&b, (char)(0xC0 | (cp >> 6)))) goto fail;
                        if (!pb_appendc(&b, (char)(0x80 | (cp & 0x3F)))) goto fail;
                    } else {
                        if (!pb_appendc(&b, (char)(0xE0 | (cp >> 12)))) goto fail;
                        if (!pb_appendc(&b, (char)(0x80 | ((cp >> 6) & 0x3F)))) goto fail;
                        if (!pb_appendc(&b, (char)(0x80 | (cp & 0x3F)))) goto fail;
                    }
                    break;
                }
                default:
                    goto fail;
            }
        } else if (c < 0x20) {
            /* Caracteres de control sin escape no son válidos en JSON. */
            goto fail;
        } else {
            if (!pb_appendc(&b, (char)c)) goto fail;
        }
    }

fail:
    free(b.data);
    return NULL;
}

/* Devuelve un nodo cJSON_Number o NULL. */
static cJSON *parse_number(parser_ctx *p)
{
    size_t start = p->pos;

    /* Avanza mientras los caracteres puedan formar parte de un número.
     * La validación real la hace strtod() a continuación. */
    while (p->pos < p->len) {
        char c = p->data[p->pos];
        if ((c >= '0' && c <= '9') || c == '-' || c == '+' ||
            c == '.' || c == 'e' || c == 'E')
            p->pos++;
        else
            break;
    }

    char *end = NULL;
    double d = strtod(p->data + start, &end);
    if (end != p->data + p->pos) return NULL;

    cJSON *item = cjson_new_node();
    if (!item) return NULL;
    item->type        = cJSON_Number;
    item->valuedouble = d;
    item->valueint    = (int)d;
    return item;
}

static cJSON *parse_array(parser_ctx *p)
{
    p->pos++; /* '[' */

    cJSON *arr = cjson_new_node();
    if (!arr) return NULL;
    arr->type = cJSON_Array;

    skip_ws(p);
    if (p->pos < p->len && p->data[p->pos] == ']') {
        p->pos++;
        return arr;
    }

    cJSON *last = NULL;
    while (1) {
        skip_ws(p);
        cJSON *item = parse_value(p);
        if (!item) { cJSON_Delete(arr); return NULL; }

        if (last) { last->next = item; item->prev = last; }
        else      { arr->child = item; }
        last = item;

        skip_ws(p);
        if (p->pos >= p->len) { cJSON_Delete(arr); return NULL; }
        char c = p->data[p->pos++];
        if (c == ']') break;
        if (c != ',') { cJSON_Delete(arr); return NULL; }
    }
    return arr;
}

static cJSON *parse_object(parser_ctx *p)
{
    p->pos++; /* '{' */

    cJSON *obj = cjson_new_node();
    if (!obj) return NULL;
    obj->type = cJSON_Object;

    skip_ws(p);
    if (p->pos < p->len && p->data[p->pos] == '}') {
        p->pos++;
        return obj;
    }

    cJSON *last = NULL;
    while (1) {
        skip_ws(p);
        cJSON *key = parse_string(p);
        if (!key) { cJSON_Delete(obj); return NULL; }

        skip_ws(p);
        if (p->pos >= p->len || p->data[p->pos] != ':') {
            cJSON_Delete(key);
            cJSON_Delete(obj);
            return NULL;
        }
        p->pos++;

        cJSON *val = parse_value(p);
        if (!val) {
            cJSON_Delete(key);
            cJSON_Delete(obj);
            return NULL;
        }

        /* Transferimos la cadena de la clave al nodo valor. */
        val->string = key->valuestring;
        key->valuestring = NULL;
        cJSON_Delete(key);

        if (last) { last->next = val; val->prev = last; }
        else      { obj->child = val; }
        last = val;

        skip_ws(p);
        if (p->pos >= p->len) { cJSON_Delete(obj); return NULL; }
        char c = p->data[p->pos++];
        if (c == '}') break;
        if (c != ',') { cJSON_Delete(obj); return NULL; }
    }
    return obj;
}

static cJSON *parse_value(parser_ctx *p)
{
    skip_ws(p);
    if (p->pos >= p->len) return NULL;

    char c = p->data[p->pos];
    switch (c) {
        case '{': return parse_object(p);
        case '[': return parse_array(p);
        case '"': return parse_string(p);

        case 't':
            if (p->pos + 4 <= p->len &&
                memcmp(p->data + p->pos, "true", 4) == 0) {
                p->pos += 4;
                cJSON *item = cjson_new_node();
                if (item) item->type = cJSON_True;
                return item;
            }
            return NULL;

        case 'f':
            if (p->pos + 5 <= p->len &&
                memcmp(p->data + p->pos, "false", 5) == 0) {
                p->pos += 5;
                cJSON *item = cjson_new_node();
                if (item) item->type = cJSON_False;
                return item;
            }
            return NULL;

        case 'n':
            if (p->pos + 4 <= p->len &&
                memcmp(p->data + p->pos, "null", 4) == 0) {
                p->pos += 4;
                cJSON *item = cjson_new_node();
                if (item) item->type = cJSON_NULL;
                return item;
            }
            return NULL;

        default:
            if (c == '-' || (c >= '0' && c <= '9'))
                return parse_number(p);
            return NULL;
    }
}

cJSON *cJSON_ParseWithLength(const char *value, size_t length)
{
    if (!value) return NULL;

    parser_ctx p = { value, length, 0 };
    skip_ws(&p);

    cJSON *item = parse_value(&p);
    if (!item) return NULL;

    skip_ws(&p);
    if (p.pos != p.len) {
        cJSON_Delete(item);
        return NULL;
    }
    return item;
}

cJSON *cJSON_Parse(const char *value)
{
    if (!value) return NULL;
    return cJSON_ParseWithLength(value, strlen(value));
}

/* ============================================================================
 *  Delete
 * ============================================================================
 */

void cJSON_Delete(cJSON *item)
{
    while (item) {
        cJSON *next = item->next;

        if (item->child) cJSON_Delete(item->child);
        if (item->valuestring) free(item->valuestring);
        if (item->string)      free(item->string);
        free(item);

        item = next;
    }
}

void cJSON_free(void *object)
{
    free(object);
}

/* ============================================================================
 *  Acceso a objetos y arrays
 * ============================================================================
 */

cJSON *cJSON_GetObjectItem(const cJSON *object, const char *string)
{
    if (!object || !string) return NULL;
    if (!cJSON_IsObject(object)) return NULL;

    for (cJSON *c = object->child; c; c = c->next) {
        if (c->string && strcmp(c->string, string) == 0)
            return c;
    }
    return NULL;
}

cJSON *cJSON_GetObjectItemCaseSensitive(const cJSON *object, const char *string)
{
    /* Nuestra implementación es siempre case-sensitive. */
    return cJSON_GetObjectItem(object, string);
}

int cJSON_GetArraySize(const cJSON *array)
{
    if (!array) return 0;
    int n = 0;
    for (const cJSON *c = array->child; c; c = c->next) n++;
    return n;
}

cJSON *cJSON_GetArrayItem(const cJSON *array, int index)
{
    if (!array || index < 0) return NULL;
    cJSON *c = array->child;
    while (c && index > 0) { c = c->next; index--; }
    return c;
}

/* ============================================================================
 *  Creación de nodos
 * ============================================================================
 */

static cJSON *create_typed(int type)
{
    cJSON *item = cjson_new_node();
    if (item) item->type = type;
    return item;
}

cJSON *cJSON_CreateNull(void)   { return create_typed(cJSON_NULL); }
cJSON *cJSON_CreateTrue(void)   { return create_typed(cJSON_True); }
cJSON *cJSON_CreateFalse(void)  { return create_typed(cJSON_False); }
cJSON *cJSON_CreateBool(int b)  { return create_typed(b ? cJSON_True : cJSON_False); }
cJSON *cJSON_CreateArray(void)  { return create_typed(cJSON_Array); }
cJSON *cJSON_CreateObject(void) { return create_typed(cJSON_Object); }

cJSON *cJSON_CreateNumber(double num)
{
    cJSON *item = create_typed(cJSON_Number);
    if (item) {
        item->valuedouble = num;
        item->valueint    = (int)num;
    }
    return item;
}

cJSON *cJSON_CreateString(const char *string)
{
    cJSON *item = create_typed(cJSON_String);
    if (!item) return NULL;
    item->valuestring = cjson_strdup(string ? string : "");
    if (!item->valuestring) { free(item); return NULL; }
    return item;
}

/* ============================================================================
 *  Inserción
 * ============================================================================
 */

void cJSON_AddItemToArray(cJSON *array, cJSON *item)
{
    if (!array || !item) return;

    if (!array->child) {
        array->child = item;
    } else {
        cJSON *c = array->child;
        while (c->next) c = c->next;
        c->next    = item;
        item->prev = c;
    }
}

void cJSON_AddItemToObject(cJSON *object, const char *string, cJSON *item)
{
    if (!object || !item || !string) return;

    if (item->string) free(item->string);
    item->string = cjson_strdup(string);
    if (!item->string) return;

    cJSON_AddItemToArray(object, item);
}

cJSON *cJSON_AddNullToObject(cJSON *object, const char *name)
{
    cJSON *item = cJSON_CreateNull();
    if (item) cJSON_AddItemToObject(object, name, item);
    return item;
}

cJSON *cJSON_AddTrueToObject(cJSON *object, const char *name)
{
    cJSON *item = cJSON_CreateTrue();
    if (item) cJSON_AddItemToObject(object, name, item);
    return item;
}

cJSON *cJSON_AddFalseToObject(cJSON *object, const char *name)
{
    cJSON *item = cJSON_CreateFalse();
    if (item) cJSON_AddItemToObject(object, name, item);
    return item;
}

cJSON *cJSON_AddBoolToObject(cJSON *object, const char *name, int boolean)
{
    cJSON *item = cJSON_CreateBool(boolean);
    if (item) cJSON_AddItemToObject(object, name, item);
    return item;
}

cJSON *cJSON_AddNumberToObject(cJSON *object, const char *name, double number)
{
    cJSON *item = cJSON_CreateNumber(number);
    if (item) cJSON_AddItemToObject(object, name, item);
    return item;
}

cJSON *cJSON_AddStringToObject(cJSON *object, const char *name, const char *string)
{
    cJSON *item = cJSON_CreateString(string);
    if (item) cJSON_AddItemToObject(object, name, item);
    return item;
}

/* ============================================================================
 *  Duplicado
 * ============================================================================
 */

cJSON *cJSON_Duplicate(const cJSON *item, int recurse)
{
    if (!item) return NULL;

    cJSON *copy = cjson_new_node();
    if (!copy) return NULL;

    copy->type        = item->type & ~cJSON_IsReference;
    copy->valueint    = item->valueint;
    copy->valuedouble = item->valuedouble;

    if (item->valuestring) {
        copy->valuestring = cjson_strdup(item->valuestring);
        if (!copy->valuestring) { cJSON_Delete(copy); return NULL; }
    }
    if (item->string) {
        copy->string = cjson_strdup(item->string);
        if (!copy->string) { cJSON_Delete(copy); return NULL; }
    }

    if (recurse) {
        cJSON *last = NULL;
        for (const cJSON *c = item->child; c; c = c->next) {
            cJSON *child_copy = cJSON_Duplicate(c, 1);
            if (!child_copy) { cJSON_Delete(copy); return NULL; }
            child_copy->prev = last;
            if (last) last->next = child_copy;
            else      copy->child = child_copy;
            last = child_copy;
        }
    }
    return copy;
}
