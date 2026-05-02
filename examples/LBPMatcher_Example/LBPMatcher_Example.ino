/**
 * @file LBPMatcher_Example.ino
 * @brief Ejemplo de uso completo de la librería LBPMatcher
 *
 * Demuestra:
 *   1. Inicialización con backend SPIFFS
 *   2. Registro de histogramas con metadatos
 *   3. Búsqueda con histograma uint16_t (desde sensor/FPGA)
 *   4. Búsqueda con histograma float
 *   5. Persistencia: guardar y cargar desde flash
 *   6. Eliminación de registros
 *   7. Manejo de errores
 *
 * Hardware: ESP32 (cualquier variante)
 * Framework: Arduino
 */

#include <Arduino.h>
#include "LBPMatcher.h"

// ─── Instancia global ──────────────────────────────────────────────────────
// Cambia LBP_STORAGE_SPIFFS por LBP_STORAGE_NVS o LBP_STORAGE_RAM según necesidad
LBPMatcher matcher(LBP_STORAGE_SPIFFS);

// ─── Prototipos de funciones de ejemplo ───────────────────────────────────
void demo_registrar_histogramas();
void demo_busqueda_float();
void demo_busqueda_uint16();
void demo_persistencia();
void demo_eliminacion();
void demo_umbral_ajustable();
void printResult(const LBPMatchResult& r);

// ─── Histogramas de ejemplo ────────────────────────────────────────────────
// Simulan salidas de un descriptor LBP de 256 bins.
// En un sistema real estos vendrían de un sensor, FPGA, archivo, etc.

// Clase A: textura rugosa (picos en bins bajos)
static const float HIST_CLASE_A[256] = {
    120, 95, 80, 70, 60, 55, 50, 45, 42, 40,
    38,  36, 34, 32, 30, 28, 26, 24, 22, 20,
    18,  16, 14, 12, 10,  9,  8,  7,  6,  5,
     4,   4,  3,  3,  2,  2,  2,  1,  1,  1,
    /* resto 0 */
};

// Clase B: textura suave (distribución más plana)
static const float HIST_CLASE_B[256] = {
    10, 10, 10, 10, 10, 10, 10, 10, 10, 10,
    10, 10, 10, 10, 10, 10, 10, 10, 10, 10,
    10, 10, 10, 10, 10,  9,  9,  9,  9,  9,
     9,  8,  8,  8,  8,  7,  7,  7,  6,  6,
     6,  5,  5,  5,  4,  4,  3,  3,  2,  1,
    /* resto 0 */
};

// Variante de Clase A (ligeramente diferente, debe coincidir con A)
static const float HIST_CLASE_A_VAR[256] = {
    118, 93, 82, 68, 62, 53, 51, 44, 43, 39,
     37,  35, 35, 31, 29, 27, 25, 25, 21, 19,
     17,  15, 13, 11,  9,  8,  8,  6,  6,  4,
      4,   3,  3,  2,  2,  2,  1,  1,  1,  1,
    /* resto 0 */
};

// Histograma uint16_t (simula salida de FPGA o sensor)
static const uint16_t HIST_FPGA_INPUT[256] = {
    500, 420, 380, 310, 280, 260, 240, 220, 210, 195,
    185, 175, 165, 155, 148, 140, 132, 125, 118, 110,
    100,  90,  80,  70,  60,  52,  44,  38,  32,  26,
     20,  15,  12,  10,   8,   6,   4,   3,   2,   1,
    /* resto 0 */
};

// ──────────────────────────────────────────────────────────────────────────
// SETUP
// ──────────────────────────────────────────────────────────────────────────

void setup()
{
    Serial.begin(115200);
    delay(1000);
    Serial.println(F("\n\n============================"));
    Serial.println(F("  LBPMatcher – Demo ESP32   "));
    Serial.println(F("============================\n"));

    // ── 1. Inicializar ────────────────────────────────────────────────────
    int err = matcher.begin();
    if (err != LBP_OK) {
        Serial.printf("ERROR en begin(): %d\n", err);
        Serial.println(F("Verificar partición SPIFFS en platformio.ini o Arduino IDE."));
        while (true) delay(1000);
    }

    // ── 2. Intentar cargar BD desde flash ─────────────────────────────────
    err = matcher.loadFromFlash();
    if (err != LBP_OK || matcher.getRecordCount() == 0) {
        Serial.println(F("BD vacía o no existente. Registrando histogramas iniciales..."));
        demo_registrar_histogramas();
        matcher.saveToFlash();
    } else {
        Serial.println(F("BD cargada desde flash:"));
        matcher.printDatabaseInfo();
    }

    // ── 3. Configurar umbral ───────────────────────────────────────────────
    matcher.setThreshold(0.25f);
    Serial.printf("Umbral configurado: %.3f\n\n", matcher.getThreshold());

    // ── 4. Demos ──────────────────────────────────────────────────────────
    demo_busqueda_float();
    demo_busqueda_uint16();
    demo_umbral_ajustable();
    demo_eliminacion();
    demo_persistencia();

    Serial.println(F("\n--- Demo completado. Loop en idle. ---"));
}

// ──────────────────────────────────────────────────────────────────────────
// LOOP
// ──────────────────────────────────────────────────────────────────────────

void loop()
{
    // En producción: aquí recibirías histogramas de un sensor en tiempo real.
    // Ejemplo simulado cada 10 segundos:
    static uint32_t lastMs = 0;
    if (millis() - lastMs > 10000) {
        lastMs = millis();

        Serial.println(F("\n[Loop] Simulando consulta en tiempo real..."));

        // Usar variante de A como entrada
        float queryHist[LBP_HISTOGRAM_BINS];
        memcpy(queryHist, HIST_CLASE_A_VAR, sizeof(HIST_CLASE_A_VAR));

        LBPMatchResult result;
        int err = matcher.findBestMatch(queryHist, &result);

        if (err == LBP_OK) {
            Serial.println(F("[Loop] ✓ MATCH encontrado:"));
            printResult(result);
        } else if (err == LBP_ERR_NOMATCH) {
            Serial.printf("[Loop] ✗ Sin match (distancia=%.4f, umbral=%.4f)\n",
                          result.distance, matcher.getThreshold());
        } else {
            Serial.printf("[Loop] ERROR: %d\n", err);
        }
    }
}

// ──────────────────────────────────────────────────────────────────────────
// FUNCIONES DEMO
// ──────────────────────────────────────────────────────────────────────────

/**
 * @brief Registra histogramas de ejemplo en la BD
 */
void demo_registrar_histogramas()
{
    Serial.println(F("\n=== DEMO: Registrar histogramas ==="));

    HistogramRecord rec;

    // ── Clase A ────────────────────────────────────────────────────────────
    memset(&rec, 0, sizeof(rec));
    strncpy(rec.name, "textura_rugosa_A", LBP_NAME_MAX_LEN);
    rec.category        = 1;
    rec.confidence_hint = 0.95f;
    rec.timestamp       = 1700000000UL; // Timestamp fijo para reproducibilidad
    memcpy(rec.histogram, HIST_CLASE_A, sizeof(HIST_CLASE_A));
    // NOTA: addHistogram() normaliza internamente, no hace falta hacerlo antes

    int32_t idA = matcher.addHistogram(&rec);
    if (idA > 0) {
        Serial.printf("  ✓ Clase A registrada con ID=%d\n", idA);
    } else {
        Serial.printf("  ✗ Error al registrar Clase A: %d\n", idA);
    }

    // ── Clase B ────────────────────────────────────────────────────────────
    memset(&rec, 0, sizeof(rec));
    strncpy(rec.name, "textura_suave_B", LBP_NAME_MAX_LEN);
    rec.category        = 2;
    rec.confidence_hint = 0.90f;
    rec.timestamp       = 1700000100UL;
    memcpy(rec.histogram, HIST_CLASE_B, sizeof(HIST_CLASE_B));

    int32_t idB = matcher.addHistogram(&rec);
    if (idB > 0) {
        Serial.printf("  ✓ Clase B registrada con ID=%d\n", idB);
    } else {
        Serial.printf("  ✗ Error al registrar Clase B: %d\n", idB);
    }

    // ── Registro con ID manual ─────────────────────────────────────────────
    memset(&rec, 0, sizeof(rec));
    rec.id = 999; // ID manual
    strncpy(rec.name, "patron_referencia", LBP_NAME_MAX_LEN);
    rec.category        = 3;
    rec.confidence_hint = 0.80f;
    // Histograma sintético: uniforme
    for (int i = 0; i < LBP_HISTOGRAM_BINS; i++) {
        rec.histogram[i] = 1.0f;
    }

    int32_t idRef = matcher.addHistogram(&rec);
    if (idRef > 0) {
        Serial.printf("  ✓ Referencia registrada con ID=%d\n", idRef);
    }

    matcher.printDatabaseInfo();
}

/**
 * @brief Demo de búsqueda con histograma float
 */
void demo_busqueda_float()
{
    Serial.println(F("\n=== DEMO: Búsqueda con float (variante de Clase A) ==="));

    // Usar HIST_CLASE_A_VAR como consulta (debe coincidir con Clase A)
    float queryHist[LBP_HISTOGRAM_BINS];
    memcpy(queryHist, HIST_CLASE_A_VAR, sizeof(HIST_CLASE_A_VAR));

    LBPMatchResult result;
    int err = matcher.findBestMatch(queryHist, &result);

    if (err == LBP_OK) {
        Serial.println(F("  ✓ MATCH encontrado:"));
        printResult(result);
    } else if (err == LBP_ERR_NOMATCH) {
        Serial.println(F("  ✗ Sin coincidencia (distancia ≥ umbral)"));
        Serial.printf("     Distancia mínima: %.4f | Umbral: %.4f\n",
                      result.distance, matcher.getThreshold());
        Serial.printf("     Mejor candidato: '%s' (ID=%u)\n", result.name, result.id);
    } else {
        Serial.printf("  ✗ Error: %d\n", err);
    }
}

/**
 * @brief Demo de búsqueda con histograma uint16_t (simula salida de FPGA)
 */
void demo_busqueda_uint16()
{
    Serial.println(F("\n=== DEMO: Búsqueda con uint16_t (entrada FPGA) ==="));

    LBPMatchResult result;
    // La conversión float y normalización son automáticas
    int err = matcher.findBestMatch((uint16_t*)HIST_FPGA_INPUT, &result);

    if (err == LBP_OK) {
        Serial.println(F("  ✓ MATCH encontrado:"));
        printResult(result);
    } else if (err == LBP_ERR_NOMATCH) {
        Serial.println(F("  ✗ Sin coincidencia exacta."));
        Serial.printf("     Distancia mínima: %.4f\n", result.distance);
        Serial.printf("     Registro más cercano: '%s'\n", result.name);
    } else {
        Serial.printf("  ✗ Error: %d\n", err);
    }
}

/**
 * @brief Demo de ajuste dinámico del umbral
 */
void demo_umbral_ajustable()
{
    Serial.println(F("\n=== DEMO: Efecto del umbral ==="));

    float queryHist[LBP_HISTOGRAM_BINS];
    memcpy(queryHist, HIST_CLASE_A_VAR, sizeof(HIST_CLASE_A_VAR));
    LBPMatchResult result;

    float thresholds[] = {0.01f, 0.05f, 0.15f, 0.30f, 0.50f};
    for (int t = 0; t < 5; t++) {
        matcher.setThreshold(thresholds[t]);
        int err = matcher.findBestMatch(queryHist, &result);
        Serial.printf("  Umbral=%.2f | dist=%.4f | %s\n",
                      thresholds[t],
                      result.distance,
                      (err == LBP_OK) ? "MATCH" : "NO MATCH");
    }

    // Restaurar umbral
    matcher.setThreshold(0.25f);
}

/**
 * @brief Demo de eliminación de registros
 */
void demo_eliminacion()
{
    Serial.println(F("\n=== DEMO: Eliminación de registros ==="));

    Serial.printf("  Registros antes: %d\n", matcher.getRecordCount());

    // Eliminar el registro con ID=999 (patron_referencia)
    int err = matcher.removeHistogram(999);
    if (err == LBP_OK) {
        Serial.println(F("  ✓ Registro ID=999 eliminado."));
    } else {
        Serial.printf("  ✗ Error al eliminar ID=999: %d\n", err);
    }

    // Intentar eliminar un ID inexistente
    err = matcher.removeHistogram(9999);
    if (err == LBP_ERR_NOT_FOUND) {
        Serial.println(F("  ✓ Correcto: ID=9999 no encontrado (LBP_ERR_NOT_FOUND)."));
    }

    Serial.printf("  Registros después: %d\n", matcher.getRecordCount());
}

/**
 * @brief Demo de persistencia: guardar y recargar
 */
void demo_persistencia()
{
    Serial.println(F("\n=== DEMO: Persistencia ==="));

    int err = matcher.saveToFlash();
    if (err == LBP_OK) {
        Serial.println(F("  ✓ BD guardada en flash."));
    } else {
        Serial.printf("  ✗ Error al guardar: %d\n", err);
        return;
    }

    // Simular un reinicio: limpiar y recargar
    matcher.clearAll();
    Serial.printf("  Registros tras clearAll(): %d\n", matcher.getRecordCount());

    err = matcher.loadFromFlash();
    if (err == LBP_OK) {
        Serial.printf("  ✓ BD recargada desde flash. Registros: %d\n",
                      matcher.getRecordCount());
        matcher.printDatabaseInfo();
    } else {
        Serial.printf("  ✗ Error al cargar desde flash: %d\n", err);
    }
}

/**
 * @brief Imprime un resultado de búsqueda formateado
 */
void printResult(const LBPMatchResult& r)
{
    Serial.println(F("  ┌─────────────────────────────────────┐"));
    Serial.printf ("  │  MATCH: %-28s│\n", r.matched ? "SÍ" : "NO");
    Serial.printf ("  │  ID:        %-25u│\n", r.id);
    Serial.printf ("  │  Nombre:    %-25s│\n", r.name);
    Serial.printf ("  │  Categoría: %-25u│\n", r.category);
    Serial.printf ("  │  Distancia: %-25.6f│\n", r.distance);
    Serial.printf ("  │  Índice BD: %-25d│\n", r.recordIndex);
    Serial.println(F("  └─────────────────────────────────────┘"));
}
