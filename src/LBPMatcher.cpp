/**
 * @file LBPMatcher.cpp
 * @brief Implementación del sistema de comparación de histogramas LBP
 * @version 1.0.0
 *
 * Compilado con Arduino framework para ESP32.
 * Requiere SPIFFS o NVS habilitados en el proyecto si se usan esos backends.
 */

#include "LBPMatcher.h"

// ─── Inclusiones condicionales por backend ─────────────────────────────────
#if defined(ARDUINO_ARCH_ESP32)
  #include <SPIFFS.h>
  #include <Preferences.h>          // Wrapper NVS para ESP32
#endif

// ─── Constructor ───────────────────────────────────────────────────────────

LBPMatcher::LBPMatcher(LBPStorageType storage)
    : _count(0),
      _threshold(LBP_DEFAULT_THRESHOLD),
      _storage(storage),
      _nextId(1),
      _lastError(LBP_OK),
      _initialized(false)
{
    memset(_db,       0, sizeof(_db));
    memset(_tempHist, 0, sizeof(_tempHist));
}

// ─── Inicialización ────────────────────────────────────────────────────────

int LBPMatcher::begin()
{
    bool ok = true;

    switch (_storage) {
        case LBP_STORAGE_SPIFFS:
            ok = _initSPIFFS();
            break;
        case LBP_STORAGE_NVS:
            ok = _initNVS();
            break;
        case LBP_STORAGE_RAM:
        default:
            // Nada que inicializar
            break;
    }

    if (!ok) {
        _setError(LBP_ERR_INIT);
        Serial.println(F("[LBPMatcher] ERROR: fallo al inicializar el backend de almacenamiento"));
        return LBP_ERR_INIT;
    }

    _initialized = true;
    Serial.print(F("[LBPMatcher] Inicializado. Backend: "));
    switch (_storage) {
        case LBP_STORAGE_SPIFFS: Serial.println(F("SPIFFS")); break;
        case LBP_STORAGE_NVS:    Serial.println(F("NVS"));    break;
        default:                 Serial.println(F("RAM"));    break;
    }
    return LBP_OK;
}

// ─── Carga desde flash ─────────────────────────────────────────────────────

int LBPMatcher::loadFromFlash()
{
    if (!_initialized) {
        _setError(LBP_ERR_INIT);
        return LBP_ERR_INIT;
    }
    if (_storage == LBP_STORAGE_RAM) {
        // Nada que cargar en RAM pura
        return LBP_OK;
    }

    int ret = LBP_ERR_IO;
    if (_storage == LBP_STORAGE_SPIFFS) {
        ret = _loadSPIFFS();
    } else if (_storage == LBP_STORAGE_NVS) {
        ret = _loadNVS();
    }

    if (ret == LBP_OK) {
        Serial.printf("[LBPMatcher] %d registro(s) cargado(s) desde flash.\n", _count);
    } else {
        Serial.println(F("[LBPMatcher] WARN: No se encontraron datos en flash o error de lectura."));
    }
    return ret;
}

// ─── Guardar en flash ──────────────────────────────────────────────────────

int LBPMatcher::saveToFlash()
{
    if (!_initialized) {
        _setError(LBP_ERR_INIT);
        return LBP_ERR_INIT;
    }
    if (_storage == LBP_STORAGE_RAM) {
        return LBP_OK; // No hay donde guardar
    }

    int ret = LBP_ERR_IO;
    if (_storage == LBP_STORAGE_SPIFFS) {
        ret = _saveSPIFFS();
    } else if (_storage == LBP_STORAGE_NVS) {
        ret = _saveNVS();
    }

    if (ret == LBP_OK) {
        Serial.printf("[LBPMatcher] %d registro(s) guardado(s) en flash.\n", _count);
    } else {
        Serial.println(F("[LBPMatcher] ERROR: fallo al guardar en flash."));
    }
    return ret;
}

// ─── Agregar histograma ────────────────────────────────────────────────────

int32_t LBPMatcher::addHistogram(HistogramRecord* record)
{
    if (record == nullptr) {
        _setError(LBP_ERR_INVALID);
        return LBP_ERR_INVALID;
    }
    if (_count >= LBP_MAX_RECORDS) {
        _setError(LBP_ERR_FULL);
        Serial.println(F("[LBPMatcher] ERROR: Base de datos llena."));
        return LBP_ERR_FULL;
    }

    // Copiar registro al siguiente slot disponible
    HistogramRecord* slot = &_db[_count];
    memcpy(slot, record, sizeof(HistogramRecord));

    // Normalizar el histograma antes de guardar
    normalize(slot->histogram);

    // Asignar ID único si no tiene
    if (slot->id == 0) {
        slot->id = _generateId();
    } else {
        // Asegurar que _nextId siempre sea mayor que cualquier ID manual
        if (slot->id >= _nextId) {
            _nextId = slot->id + 1;
        }
    }

    // Marcar como activo
    slot->active = 1;

    // Asignar timestamp si no tiene
    if (slot->timestamp == 0) {
        slot->timestamp = (uint32_t)(millis() / 1000UL);
    }

    uint32_t assignedId = slot->id;
    _count++;

    Serial.printf("[LBPMatcher] Registro agregado. ID=%u, Nombre='%s', Total=%d\n",
                  assignedId, slot->name, _count);

    return (int32_t)assignedId;
}

// ─── Eliminar histograma (soft-delete) ────────────────────────────────────

int LBPMatcher::removeHistogram(uint32_t id)
{
    int idx = _findIndexById(id);
    if (idx < 0) {
        _setError(LBP_ERR_NOT_FOUND);
        return LBP_ERR_NOT_FOUND;
    }

    // Soft-delete: mover el último registro activo al hueco
    // Esto evita fragmentación sin malloc
    _db[idx].active = 0;

    // Compactar array: mover el último al lugar del eliminado
    if (idx < (int)(_count - 1)) {
        memcpy(&_db[idx], &_db[_count - 1], sizeof(HistogramRecord));
        memset(&_db[_count - 1], 0, sizeof(HistogramRecord));
    } else {
        memset(&_db[_count - 1], 0, sizeof(HistogramRecord));
    }
    _count--;

    Serial.printf("[LBPMatcher] Registro ID=%u eliminado. Total=%d\n", id, _count);
    return LBP_OK;
}

// ─── Limpiar toda la BD ────────────────────────────────────────────────────

void LBPMatcher::clearAll()
{
    memset(_db, 0, sizeof(_db));
    _count  = 0;
    _nextId = 1;
    Serial.println(F("[LBPMatcher] Base de datos limpiada."));
}

// ─── Actualizar metadatos ──────────────────────────────────────────────────

int LBPMatcher::updateMetadata(uint32_t id, const char* name,
                               uint16_t category, float confidence_hint)
{
    int idx = _findIndexById(id);
    if (idx < 0) {
        _setError(LBP_ERR_NOT_FOUND);
        return LBP_ERR_NOT_FOUND;
    }

    if (name != nullptr) {
        strncpy(_db[idx].name, name, LBP_NAME_MAX_LEN - 1);
        _db[idx].name[LBP_NAME_MAX_LEN - 1] = '\0';
    }
    _db[idx].category        = category;
    _db[idx].confidence_hint = confidence_hint;

    return LBP_OK;
}

// ─── Búsqueda: versión float ───────────────────────────────────────────────

int LBPMatcher::findBestMatch(float* inputHist, LBPMatchResult* result)
{
    if (inputHist == nullptr || result == nullptr) {
        _setError(LBP_ERR_INVALID);
        return LBP_ERR_INVALID;
    }
    if (_count == 0) {
        _setError(LBP_ERR_INVALID);
        Serial.println(F("[LBPMatcher] WARN: Base de datos vacía."));
        return LBP_ERR_INVALID;
    }

    // Copiar y normalizar el histograma de entrada en buffer temporal
    memcpy(_tempHist, inputHist, LBP_HISTOGRAM_BINS * sizeof(float));
    normalize(_tempHist);

    // Inicializar resultado
    result->recordIndex = -1;
    result->id          = 0;
    result->distance    = 1e9f; // "infinito"
    result->matched     = false;
    result->name[0]     = '\0';
    result->category    = 0;

    float minDist = 1e9f;
    int   bestIdx = -1;

    // ─── Búsqueda lineal: comparar contra todos los registros ───────────
    for (uint16_t i = 0; i < _count; i++) {
        if (_db[i].active == 0) continue; // Por si quedara algún inactivo

        float d = chiSquare(_tempHist, (float*)_db[i].histogram);

        if (d < minDist) {
            minDist = d;
            bestIdx = (int)i;
        }
    }

    if (bestIdx < 0) {
        _setError(LBP_ERR_NOMATCH);
        return LBP_ERR_NOMATCH;
    }

    // Llenar resultado
    result->recordIndex = bestIdx;
    result->id          = _db[bestIdx].id;
    result->distance    = minDist;
    result->category    = _db[bestIdx].category;
    strncpy(result->name, _db[bestIdx].name, LBP_NAME_MAX_LEN - 1);
    result->name[LBP_NAME_MAX_LEN - 1] = '\0';

    // Aplicar umbral
    if (minDist < _threshold) {
        result->matched = true;
        return LBP_OK;
    } else {
        result->matched = false;
        _setError(LBP_ERR_NOMATCH);
        return LBP_ERR_NOMATCH;
    }
}

// ─── Búsqueda: versión uint16_t ───────────────────────────────────────────

int LBPMatcher::findBestMatch(uint16_t* inputHist, LBPMatchResult* result)
{
    if (inputHist == nullptr) {
        _setError(LBP_ERR_INVALID);
        return LBP_ERR_INVALID;
    }

    // Convertir uint16_t → float en buffer temporal
    for (uint16_t i = 0; i < LBP_HISTOGRAM_BINS; i++) {
        _tempHist[i] = (float)inputHist[i];
    }

    // Delegar a la versión float (normaliza internamente)
    return findBestMatch(_tempHist, result);
}

// ─── Configuración del umbral ──────────────────────────────────────────────

void LBPMatcher::setThreshold(float t)
{
    if (t > 0.0f) {
        _threshold = t;
    }
}

float LBPMatcher::getThreshold() const
{
    return _threshold;
}

// ─── Normalización ─────────────────────────────────────────────────────────

void LBPMatcher::normalize(float* hist)
{
    if (hist == nullptr) return;

    float sum = 0.0f;
    for (uint16_t i = 0; i < LBP_HISTOGRAM_BINS; i++) {
        sum += hist[i];
    }

    if (sum < LBP_CHI_EPSILON) {
        // Histograma vacío: distribuir uniformemente
        float uniform = 1.0f / (float)LBP_HISTOGRAM_BINS;
        for (uint16_t i = 0; i < LBP_HISTOGRAM_BINS; i++) {
            hist[i] = uniform;
        }
        return;
    }

    float invSum = 1.0f / sum;
    for (uint16_t i = 0; i < LBP_HISTOGRAM_BINS; i++) {
        hist[i] *= invSum;
    }
}

// ─── Distancia Chi-cuadrado ────────────────────────────────────────────────

float LBPMatcher::chiSquare(float* h1, float* h2)
{
    if (h1 == nullptr || h2 == nullptr) return 1e9f;

    float dist = 0.0f;
    for (uint16_t i = 0; i < LBP_HISTOGRAM_BINS; i++) {
        float xi = h1[i];
        float yi = h2[i];
        float diff = xi - yi;
        // d_i = (xi - yi)² / (xi + yi + ε)
        dist += (diff * diff) / (xi + yi + LBP_CHI_EPSILON);
    }
    return dist;
}

// ─── Consultas de estado ───────────────────────────────────────────────────

uint16_t LBPMatcher::getRecordCount() const
{
    return _count;
}

uint16_t LBPMatcher::getMaxRecords() const
{
    return LBP_MAX_RECORDS;
}

const HistogramRecord* LBPMatcher::getRecordByIndex(uint16_t index) const
{
    if (index >= _count) return nullptr;
    return &_db[index];
}

const HistogramRecord* LBPMatcher::getRecordById(uint32_t id) const
{
    int idx = _findIndexById(id);
    if (idx < 0) return nullptr;
    return &_db[idx];
}

int LBPMatcher::lastError() const
{
    return _lastError;
}

// ─── Debug ────────────────────────────────────────────────────────────────

void LBPMatcher::printDatabaseInfo() const
{
    Serial.println(F("=== LBPMatcher – Base de Datos ==="));
    Serial.printf("  Registros:   %d / %d\n", _count, LBP_MAX_RECORDS);
    Serial.printf("  Umbral:      %.4f\n", _threshold);
    Serial.printf("  Siguiente ID: %u\n", _nextId);
    Serial.printf("  Backend: ");
    switch (_storage) {
        case LBP_STORAGE_SPIFFS: Serial.println("SPIFFS"); break;
        case LBP_STORAGE_NVS:    Serial.println("NVS");    break;
        default:                 Serial.println("RAM");    break;
    }
    Serial.println(F("  ID   | Nombre                          | Cat | Conf  | TS"));
    Serial.println(F("  -----|----------------------------------|-----|-------|----------"));
    for (uint16_t i = 0; i < _count; i++) {
        const HistogramRecord& r = _db[i];
        Serial.printf("  %-4u | %-32s | %-3u | %.3f | %u\n",
                      r.id, r.name, r.category, r.confidence_hint, r.timestamp);
    }
    Serial.println(F("=================================="));
}

void LBPMatcher::printHistogram(const float* hist, const char* label) const
{
    if (hist == nullptr) return;
    Serial.printf("--- %s ---\n", label);
    for (uint16_t i = 0; i < LBP_HISTOGRAM_BINS; i++) {
        Serial.printf("  [%3d] %.6f\n", i, hist[i]);
    }
}

// ─── Métodos privados ──────────────────────────────────────────────────────

int LBPMatcher::_findIndexById(uint32_t id) const
{
    for (uint16_t i = 0; i < _count; i++) {
        if (_db[i].id == id && _db[i].active == 1) {
            return (int)i;
        }
    }
    return -1;
}

uint32_t LBPMatcher::_generateId()
{
    return _nextId++;
}

bool LBPMatcher::_isValidHistogram(const float* hist) const
{
    if (hist == nullptr) return false;
    for (uint16_t i = 0; i < LBP_HISTOGRAM_BINS; i++) {
        if (hist[i] > 0.0f) return true;
    }
    return false;
}

void LBPMatcher::_setError(int code)
{
    _lastError = code;
}

// ─── Backend: SPIFFS ──────────────────────────────────────────────────────

#if defined(ARDUINO_ARCH_ESP32)

bool LBPMatcher::_initSPIFFS()
{
    if (!SPIFFS.begin(true)) { // true = formatear si necesario
        Serial.println(F("[LBPMatcher] ERROR: SPIFFS.begin() falló."));
        return false;
    }
    return true;
}

int LBPMatcher::_loadSPIFFS()
{
    if (!SPIFFS.exists(LBP_SPIFFS_PATH)) {
        Serial.println(F("[LBPMatcher] SPIFFS: archivo de BD no existe todavía."));
        return LBP_ERR_IO;
    }

    File f = SPIFFS.open(LBP_SPIFFS_PATH, "r");
    if (!f) {
        Serial.println(F("[LBPMatcher] ERROR: no se pudo abrir archivo SPIFFS."));
        _setError(LBP_ERR_IO);
        return LBP_ERR_IO;
    }

    // Leer encabezado: número de registros guardados
    uint16_t storedCount = 0;
    if (f.read((uint8_t*)&storedCount, sizeof(storedCount)) != sizeof(storedCount)) {
        f.close();
        _setError(LBP_ERR_IO);
        return LBP_ERR_IO;
    }

    if (storedCount > LBP_MAX_RECORDS) {
        storedCount = LBP_MAX_RECORDS; // Protección
    }

    _count = 0;
    for (uint16_t i = 0; i < storedCount; i++) {
        HistogramRecord rec;
        size_t bytesRead = f.read((uint8_t*)&rec, sizeof(HistogramRecord));
        if (bytesRead != sizeof(HistogramRecord)) {
            Serial.printf("[LBPMatcher] WARN: lectura incompleta en registro %d.\n", i);
            break;
        }
        if (rec.active == 1) {
            memcpy(&_db[_count], &rec, sizeof(HistogramRecord));
            if (rec.id >= _nextId) _nextId = rec.id + 1;
            _count++;
        }
    }

    f.close();
    return LBP_OK;
}

int LBPMatcher::_saveSPIFFS()
{
    File f = SPIFFS.open(LBP_SPIFFS_PATH, "w");
    if (!f) {
        Serial.println(F("[LBPMatcher] ERROR: no se pudo abrir SPIFFS para escritura."));
        _setError(LBP_ERR_IO);
        return LBP_ERR_IO;
    }

    // Escribir encabezado
    f.write((uint8_t*)&_count, sizeof(_count));

    for (uint16_t i = 0; i < _count; i++) {
        f.write((uint8_t*)&_db[i], sizeof(HistogramRecord));
    }

    f.close();
    return LBP_OK;
}

// ─── Backend: NVS ─────────────────────────────────────────────────────────

bool LBPMatcher::_initNVS()
{
    // NVS se inicializa automáticamente con esp_nvs_flash_init()
    // que Arduino hace por nosotros. Solo verificamos que Preferences funcione.
    Preferences prefs;
    bool ok = prefs.begin(LBP_NVS_NAMESPACE, true); // read-only para probar
    prefs.end();
    return ok; // Retorna true aunque el namespace no exista aún
}

int LBPMatcher::_loadNVS()
{
    Preferences prefs;
    if (!prefs.begin(LBP_NVS_NAMESPACE, true)) {
        _setError(LBP_ERR_IO);
        return LBP_ERR_IO;
    }

    uint16_t storedCount = prefs.getUShort(LBP_NVS_COUNT_KEY, 0);
    prefs.end();

    if (storedCount == 0) {
        return LBP_ERR_IO; // No hay datos
    }
    if (storedCount > LBP_MAX_RECORDS) storedCount = LBP_MAX_RECORDS;

    _count  = 0;
    _nextId = 1;

    for (uint16_t i = 0; i < storedCount; i++) {
        char key[16];
        snprintf(key, sizeof(key), "%s%d", LBP_NVS_KEY_PREFIX, i);

        Preferences p2;
        if (!p2.begin(LBP_NVS_NAMESPACE, true)) break;

        size_t sz = p2.getBytesLength(key);
        if (sz == sizeof(HistogramRecord)) {
            HistogramRecord rec;
            p2.getBytes(key, &rec, sz);
            p2.end();

            if (rec.active == 1) {
                memcpy(&_db[_count], &rec, sizeof(HistogramRecord));
                if (rec.id >= _nextId) _nextId = rec.id + 1;
                _count++;
            }
        } else {
            p2.end();
        }
    }

    return LBP_OK;
}

int LBPMatcher::_saveNVS()
{
    Preferences prefs;
    if (!prefs.begin(LBP_NVS_NAMESPACE, false)) { // false = read-write
        _setError(LBP_ERR_IO);
        return LBP_ERR_IO;
    }

    prefs.clear(); // Borrar namespace para reescribir limpio
    prefs.putUShort(LBP_NVS_COUNT_KEY, _count);

    for (uint16_t i = 0; i < _count; i++) {
        char key[16];
        snprintf(key, sizeof(key), "%s%d", LBP_NVS_KEY_PREFIX, i);
        prefs.putBytes(key, &_db[i], sizeof(HistogramRecord));
    }

    prefs.end();
    return LBP_OK;
}

#else
// ─── Stubs para compilación fuera de ESP32 (testing en PC) ────────────────

bool LBPMatcher::_initSPIFFS() { return false; }
int  LBPMatcher::_loadSPIFFS() { return LBP_ERR_IO; }
int  LBPMatcher::_saveSPIFFS() { return LBP_ERR_IO; }
bool LBPMatcher::_initNVS()    { return false; }
int  LBPMatcher::_loadNVS()    { return LBP_ERR_IO; }
int  LBPMatcher::_saveNVS()    { return LBP_ERR_IO; }

#endif // ARDUINO_ARCH_ESP32
