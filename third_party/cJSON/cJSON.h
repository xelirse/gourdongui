/* ============================================================================
 *  third_party/cJSON/cJSON.h
 *  ---------------------------------------------------------------------------
 *  Implementación propia y autocontenida de un parser/serializador JSON en C.
 *
 *  - Compatible con la API pública de cJSON 1.7.x para los símbolos expuestos.
 *  - Sin dependencias externas más allá de <stdlib.h>, <string.h> y <stdio.h>
 *    (y <math.h> en el .c).
 *  - Pensada para ser usada desde api.c: objetos con claves string, valores
 *    number/string/object/array/bool/null, parse y print con escape correcto.
 *
 *  Licencia: MIT (misma que el proyecto).
 * ============================================================================
 */

#ifndef CJSON_H
#define CJSON_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------------
 *  Tipos de nodo (bitflags, mismo esquema que cJSON upstream)
 * ---------------------------------------------------------------------------
 */
#define cJSON_Invalid  (0)
#define cJSON_False    (1 << 0)
#define cJSON_True     (1 << 1)
#define cJSON_NULL     (1 << 2)
#define cJSON_Number   (1 << 3)
#define cJSON_String   (1 << 4)
#define cJSON_Array    (1 << 5)
#define cJSON_Object   (1 << 6)
#define cJSON_Raw      (1 << 7)  /* reservado, no implementado */

/* Flags opcionales (compatibilidad API; no implementados) */
#define cJSON_IsReference  256
#define cJSON_StringIsConst 512

/* Alias común de cJSON upstream. */
typedef int cJSON_bool;

/* ---------------------------------------------------------------------------
 *  Estructura principal
 * ---------------------------------------------------------------------------
 *  Los nodos se encadenan en listas doblemente enlazadas:
 *    - `child` apunta al primer hijo (para arrays y objetos).
 *    - `next` / `prev` recorren la lista de hijos.
 *    - `string` es la clave cuando el nodo es miembro de un objeto.
 * ---------------------------------------------------------------------------
 */
typedef struct cJSON {
    struct cJSON *next;
    struct cJSON *prev;
    struct cJSON *child;

    int    type;            /* uno de cJSON_* (puede incluir flags) */
    char  *valuestring;     /* para cJSON_String */
    int    valueint;        /* para cJSON_Number (compatibilidad) */
    double valuedouble;     /* para cJSON_Number */
    char  *string;          /* clave si es miembro de un objeto */
} cJSON;

/* ---------------------------------------------------------------------------
 *  Macros de comprobación de tipo
 * ---------------------------------------------------------------------------
 */
#define cJSON_IsInvalid(item) ((item) != NULL && (((item)->type) & 0xFF) == cJSON_Invalid)
#define cJSON_IsFalse(item)   ((item) != NULL && (((item)->type) & 0xFF) == cJSON_False)
#define cJSON_IsTrue(item)    ((item) != NULL && (((item)->type) & 0xFF) == cJSON_True)
#define cJSON_IsBool(item)    ((item) != NULL && (((item)->type) & (cJSON_True | cJSON_False)) != 0)
#define cJSON_IsNull(item)    ((item) != NULL && (((item)->type) & 0xFF) == cJSON_NULL)
#define cJSON_IsNumber(item)  ((item) != NULL && (((item)->type) & 0xFF) == cJSON_Number)
#define cJSON_IsString(item)  ((item) != NULL && (((item)->type) & 0xFF) == cJSON_String)
#define cJSON_IsArray(item)   ((item) != NULL && (((item)->type) & 0xFF) == cJSON_Array)
#define cJSON_IsObject(item)  ((item) != NULL && (((item)->type) & 0xFF) == cJSON_Object)
#define cJSON_IsRaw(item)     ((item) != NULL && (((item)->type) & 0xFF) == cJSON_Raw)

/* ---------------------------------------------------------------------------
 *  Parse
 * ---------------------------------------------------------------------------
 */
cJSON *cJSON_Parse(const char *value);
cJSON *cJSON_ParseWithLength(const char *value, size_t buffer_length);

/* ---------------------------------------------------------------------------
 *  Print
 * ---------------------------------------------------------------------------
 *  Ambos devuelven una cadena asignada con malloc() que debe liberarse con
 *  free() (o cJSON_free()).
 */
char *cJSON_Print(const cJSON *item);             /* con indentación (4 espacios) */
char *cJSON_PrintUnformatted(const cJSON *item);  /* compacto, sin espacios      */

/* ---------------------------------------------------------------------------
 *  Delete
 * ---------------------------------------------------------------------------
 */
void cJSON_Delete(cJSON *item);

/* ---------------------------------------------------------------------------
 *  Acceso a objetos
 * ---------------------------------------------------------------------------
 *  Devuelven el primer miembro cuya clave coincida, o NULL.
 * ---------------------------------------------------------------------------
 */
cJSON *cJSON_GetObjectItem(const cJSON *object, const char *string);
cJSON *cJSON_GetObjectItemCaseSensitive(const cJSON *object, const char *string);

/* ---------------------------------------------------------------------------
 *  Acceso a arrays
 * ---------------------------------------------------------------------------
 */
int    cJSON_GetArraySize(const cJSON *array);
cJSON *cJSON_GetArrayItem(const cJSON *array, int index);

/* ---------------------------------------------------------------------------
 *  Creación de nodos
 * ---------------------------------------------------------------------------
 */
cJSON *cJSON_CreateNull(void);
cJSON *cJSON_CreateTrue(void);
cJSON *cJSON_CreateFalse(void);
cJSON *cJSON_CreateBool(int boolean);
cJSON *cJSON_CreateNumber(double num);
cJSON *cJSON_CreateString(const char *string);
cJSON *cJSON_CreateArray(void);
cJSON *cJSON_CreateObject(void);

/* ---------------------------------------------------------------------------
 *  Inserción
 * ---------------------------------------------------------------------------
 *  cJSON_AddItemToArray / cJSON_AddItemToObject toman posesión del nodo
 *  `item`. El llamador NO debe liberarlo después.
 *
 *  Los helpers Add*ToObject son atajos: crean el nodo y lo añaden.
 *  Devuelven el nodo creado (o NULL si falla la reserva de memoria).
 * ---------------------------------------------------------------------------
 */
void   cJSON_AddItemToArray(cJSON *array, cJSON *item);
void   cJSON_AddItemToObject(cJSON *object, const char *string, cJSON *item);

cJSON *cJSON_AddNullToObject(cJSON *object, const char *name);
cJSON *cJSON_AddTrueToObject(cJSON *object, const char *name);
cJSON *cJSON_AddFalseToObject(cJSON *object, const char *name);
cJSON *cJSON_AddBoolToObject(cJSON *object, const char *name, int boolean);
cJSON *cJSON_AddNumberToObject(cJSON *object, const char *name, double number);
cJSON *cJSON_AddStringToObject(cJSON *object, const char *name, const char *string);

/* ---------------------------------------------------------------------------
 *  Duplicado
 * ---------------------------------------------------------------------------
 *  Si `recurse != 0`, copia también los hijos recursivamente.
 * ---------------------------------------------------------------------------
 */
cJSON *cJSON_Duplicate(const cJSON *item, int recurse);

/* ---------------------------------------------------------------------------
 *  Liberación
 * ---------------------------------------------------------------------------
 *  Alias de free() para simetría con cJSON upstream.
 * ---------------------------------------------------------------------------
 */
void cJSON_free(void *object);

#ifdef __cplusplus
}
#endif

#endif /* CJSON_H */
