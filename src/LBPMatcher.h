/**
 * @file LBPMatcher.h
 * @brief Librería para comparación y gestión de histogramas LBP en ESP32
 * @version 1.0.0
 * @date 2025
 *
 * Implementa un sistema completo de comparación de histogramas usando
 * distancia Chi-cuadrado. Compatible con ESP32 (Arduino framework).
 *
 * Soporta almacenamiento en:
 *   - RAM (array estático)
 *   - Flash (SPIFFS)
 *   - NVS (Non-Volatile Storage)
 *
 * Uso de memoria estimado por registro: ~1.1 KB
 * Máximo recomendado: 100–200 registros
 */

#ifndef LBP_MATCHER_H
#define LBP_MATCHER_H

#include <Arduino.h>
#include <stdint.h>
#include <string.h>

// ─── Configuración general ─────────────────────────────────────────────────

#define LBP_HISTOGRAM_BINS      256       ///< Número de bins del histograma
#define LBP_MAX_RECORDS         150       ///< Máximo de registros en BD
#define LBP_NAME_MAX_LEN        32        ///< Longitud máxima del nombre
#define LBP_CHI_EPSILON         1e-6f     ///< Epsilon para evitar div/0
#define LBP_DEFAULT_THRESHOLD   0.3f      ///< Umbral de coincidencia por defecto
#define LBP_SPIFFS_PATH         "/lbp_db.bin"  ///< Ruta en SPIFFS
#define LBP_NVS_NAMESPACE       "lbp_ns"       ///< Namespace NVS
#define LBP_NVS_KEY_PREFIX      "rec_"         ///< Prefijo de clave NVS
#define LBP_NVS_COUNT_KEY       "count"        ///< Clave para el contador

// ─── Tipos de almacenamiento ───────────────────────────────────────────────

/**
 * @brief Backends de almacenamiento disponibles
 */
typedef enum {
    LBP_STORAGE_RAM    = 0,   ///< Solo RAM (volátil)
    LBP_STORAGE_SPIFFS = 1,   ///< Flash via SPIFFS
    LBP_STORAGE_NVS    = 2    ///< Flash via NVS
} LBPStorageType;

// ─── Códigos de error ──────────────────────────────────────────────────────

/**
 * @brief Códigos de retorno de la librería
 */
typedef enum {
    LBP_OK              =  0,   ///< Operación exitosa
    LBP_ERR_FULL        = -1,   ///< Base de datos llena
    LBP_ERR_NOT_FOUND   = -2,   ///< Registro no encontrado
    LBP_ERR_IO          = -3,   ///< Error de E/S (flash/SD)
    LBP_ERR_INVALID     = -4,   ///< Parámetro inválido
    LBP_ERR_NOMATCH     = -5,   ///< Sin coincidencia (distancia >= umbral)
    LBP_ERR_INIT        = -6    ///< Error de inicialización
} LBPError;

// ─── Resultado de búsqueda ─────────────────────────────────────────────────

/**
 * @brief Resultado devuelto por findBestMatch()
 */
typedef struct {
    int32_t  recordIndex;        ///< Índice interno del mejor match (-1 si no hay)
    uint32_t id;                 ///< ID del registro con mejor match
    float    distance;           ///< Distancia Chi-cuadrado mínima hallada
    bool     matched;            ///< true si distance < threshold
    char     name[LBP_NAME_MAX_LEN]; ///< Nombre del registro coincidente
    uint16_t category;           ///< Categoría del registro coincidente
} LBPMatchResult;

// ─── Registro de la base de datos ─────────────────────────────────────────

/**
 * @brief Estructura de un registro en la base de datos
 *
 * Cada entrada almacena el histograma normalizado (float[256])
 * más metadatos descriptivos.
 */
typedef struct __attribute__((packed)) {
    uint32_t id;                          ///< Identificador único
    float    histogram[LBP_HISTOGRAM_BINS]; ///< Histograma normalizado
    char     name[LBP_NAME_MAX_LEN];      ///< Nombre descriptivo
    uint32_t timestamp;                   ///< Unix timestamp de creación
    uint16_t category;                    ///< Categoría / clase
    float    confidence_hint;             ///< Confianza sugerida [0.0–1.0]
    uint8_t  active;                      ///< 1 = activo, 0 = eliminado (soft-delete)
    uint8_t  _pad[3];                     ///< Padding de alineación
} HistogramRecord;

// ─── Clase principal ───────────────────────────────────────────────────────

/**
 * @brief Clase principal del sistema de comparación de histogramas LBP
 *
 * Ejemplo de uso:
 * @code
 *   LBPMatcher matcher(LBP_STORAGE_SPIFFS);
 *   matcher.begin();
 *   matcher.loadFromFlash();
 *
 *   // Agregar registro
 *   HistogramRecord rec;
 *   memset(&rec, 0, sizeof(rec));
 *   strncpy(rec.name, "muestra_1", LBP_NAME_MAX_LEN);
 *   rec.category = 1;
 *   // ... llenar rec.histogram con datos crudos y normalizar ...
 *   matcher.addHistogram(&rec);
 *
 *   // Buscar coincidencia
 *   float inputHist[256] = { ... };
 *   LBPMatchResult result;
 *   int err = matcher.findBestMatch(inputHist, &result);
 * @endcode
 */
class LBPMatcher {
public:
    // ── Constructor / Destructor ──────────────────────────────────────────

    /**
     * @brief Constructor
     * @param storage Backend de almacenamiento (default: LBP_STORAGE_RAM)
     */
    explicit LBPMatcher(LBPStorageType storage = LBP_STORAGE_RAM);

    ~LBPMatcher() = default;

    // ── Inicialización ────────────────────────────────────────────────────

    /**
     * @brief Inicializa la librería y el backend de almacenamiento
     * @return LBP_OK si todo está correcto, LBP_ERR_INIT si falla el backend
     */
    int begin();

    // ── Persistencia ──────────────────────────────────────────────────────

    /**
     * @brief Carga todos los registros desde flash (SPIFFS o NVS)
     * @return LBP_OK si se cargaron registros, LBP_ERR_IO si falla la lectura
     */
    int loadFromFlash();

    /**
     * @brief Guarda todos los registros activos en flash
     * @return LBP_OK si se guarda correctamente, LBP_ERR_IO si falla
     */
    int saveToFlash();

    // ── CRUD ──────────────────────────────────────────────────────────────

    /**
     * @brief Agrega un nuevo histograma a la base de datos
     *
     * El histograma en `record->histogram` puede ser no normalizado;
     * la función lo normaliza internamente antes de guardar.
     * Asigna un ID único automáticamente si record->id == 0.
     *
     * @param record Puntero al registro a agregar (se copia internamente)
     * @return ID asignado (>0) o código de error negativo (LBP_ERR_FULL, LBP_ERR_INVALID)
     */
    int32_t addHistogram(HistogramRecord* record);

    /**
     * @brief Elimina un registro por su ID (soft-delete)
     * @param id ID del registro a eliminar
     * @return LBP_OK si se eliminó, LBP_ERR_NOT_FOUND si no existe
     */
    int removeHistogram(uint32_t id);

    /**
     * @brief Elimina todos los registros de la base de datos
     */
    void clearAll();

    /**
     * @brief Actualiza los metadatos de un registro existente (no el histograma)
     * @param id ID del registro
     * @param name Nuevo nombre (puede ser nullptr para no cambiar)
     * @param category Nueva categoría
     * @param confidence_hint Nueva confianza
     * @return LBP_OK o LBP_ERR_NOT_FOUND
     */
    int updateMetadata(uint32_t id, const char* name,
                       uint16_t category, float confidence_hint);

    // ── Búsqueda ──────────────────────────────────────────────────────────

    /**
     * @brief Busca el histograma más similar en la base de datos
     *
     * @param inputHist Array float[256] con el histograma de entrada.
     *                  Puede ser no normalizado; se normaliza internamente.
     * @param result    Puntero a LBPMatchResult donde se escriben los resultados
     * @return LBP_OK si hay coincidencia, LBP_ERR_NOMATCH si d >= threshold,
     *         LBP_ERR_INVALID si los parámetros son nullptr o la BD está vacía
     */
    int findBestMatch(float* inputHist, LBPMatchResult* result);

    /**
     * @brief Versión para histogramas de entrada uint16_t
     *
     * Convierte internamente a float y llama a findBestMatch(float*, ...)
     *
     * @param inputHist Array uint16_t[256]
     * @param result    Puntero a LBPMatchResult
     * @return Mismo comportamiento que findBestMatch(float*, ...)
     */
    int findBestMatch(uint16_t* inputHist, LBPMatchResult* result);

    // ── Configuración ─────────────────────────────────────────────────────

    /**
     * @brief Establece el umbral de distancia para considerar un match
     * @param t Valor de umbral (típicamente 0.1–0.5). Default: 0.3
     */
    void setThreshold(float t);

    /**
     * @brief Devuelve el umbral actual
     */
    float getThreshold() const;

    // ── Utilidades públicas ───────────────────────────────────────────────

    /**
     * @brief Normaliza un histograma in-place (suma → 1.0)
     * @param hist Array float[256] a normalizar
     */
    void normalize(float* hist);

    /**
     * @brief Calcula la distancia Chi-cuadrado entre dos histogramas
     *
     * d(x,y) = Σ [ (xi - yi)² / (xi + yi + ε) ]
     *
     * @param h1 Histograma 1 (float[256], debe estar normalizado)
     * @param h2 Histograma 2 (float[256], debe estar normalizado)
     * @return Distancia Chi-cuadrado ≥ 0
     */
    float chiSquare(float* h1, float* h2);

    /**
     * @brief Devuelve el número de registros activos en la BD
     */
    uint16_t getRecordCount() const;

    /**
     * @brief Devuelve el número máximo de registros permitidos
     */
    uint16_t getMaxRecords() const;

    /**
     * @brief Obtiene un puntero de solo lectura a un registro por índice
     * @param index Índice (0 a getRecordCount()-1)
     * @return Puntero al registro o nullptr si el índice es inválido
     */
    const HistogramRecord* getRecordByIndex(uint16_t index) const;

    /**
     * @brief Obtiene un puntero de solo lectura a un registro por ID
     * @param id ID del registro
     * @return Puntero al registro o nullptr si no existe
     */
    const HistogramRecord* getRecordById(uint32_t id) const;

    /**
     * @brief Imprime un resumen de la BD por Serial (debug)
     */
    void printDatabaseInfo() const;

    /**
     * @brief Imprime un histograma por Serial (debug)
     * @param hist Array float[256]
     * @param label Etiqueta descriptiva
     */
    void printHistogram(const float* hist, const char* label = "Histogram") const;

    /**
     * @brief Último código de error registrado
     */
    int lastError() const;

private:
    // ── Almacenamiento interno ────────────────────────────────────────────

    HistogramRecord _db[LBP_MAX_RECORDS]; ///< Array estático de registros
    uint16_t        _count;               ///< Registros activos actuales
    float           _threshold;           ///< Umbral de distancia
    LBPStorageType  _storage;             ///< Backend seleccionado
    uint32_t        _nextId;              ///< Contador para IDs únicos
    int             _lastError;           ///< Último error registrado
    bool            _initialized;         ///< Flag de inicialización

    // Buffer temporal reutilizable para normalización de entrada
    float           _tempHist[LBP_HISTOGRAM_BINS];

    // ── Métodos privados ──────────────────────────────────────────────────

    /**
     * @brief Busca el índice de un registro por ID
     * @return índice ≥ 0 o -1 si no existe
     */
    int  _findIndexById(uint32_t id) const;

    /**
     * @brief Inicializa SPIFFS
     * @return true si OK
     */
    bool _initSPIFFS();

    /**
     * @brief Inicializa NVS
     * @return true si OK
     */
    bool _initNVS();

    /**
     * @brief Carga desde SPIFFS
     */
    int  _loadSPIFFS();

    /**
     * @brief Guarda en SPIFFS
     */
    int  _saveSPIFFS();

    /**
     * @brief Carga desde NVS
     */
    int  _loadNVS();

    /**
     * @brief Guarda en NVS
     */
    int  _saveNVS();

    /**
     * @brief Genera el siguiente ID único
     */
    uint32_t _generateId();

    /**
     * @brief Valida que un histograma tenga al menos una entrada > 0
     */
    bool _isValidHistogram(const float* hist) const;

    /**
     * @brief Registra el último error
     */
    void _setError(int code);
};

#endif // LBP_MATCHER_H
