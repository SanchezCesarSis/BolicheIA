#pragma once
// Contrasena de las teclas que cambian la puntuacion (C, Z, T, 0-9, R).
//
// - Se pide en CADA accion: no queda "abierta" un rato.
// - 3 intentos fallidos seguidos = bloqueo de 30 s.
// - Se puede cambiar (tecla K: actual + nueva dos veces). La nueva se guarda
//   como huella (hash con sal), no en texto, en un archivo junto al programa.
// - Si se borra ese archivo vuelve la contrasena inicial (CLAVE_INICIAL).
//
// Sin OpenCV ni Windows: se prueba en tests/test_reglas.cpp.

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <utility>

inline constexpr const char* CLAVE_INICIAL = "CDV2000";
inline constexpr const char* ARCHIVO_CLAVE = "clave_correccion.dat";
inline constexpr int CLAVE_INTENTOS = 3;
inline constexpr int64_t CLAVE_MS_BLOQUEO = 30000;
inline constexpr std::size_t CLAVE_MIN_LETRAS = 4;
inline constexpr std::size_t CLAVE_MAX_LETRAS = 20;

class ClaveCorreccion {
public:
    enum class Resultado { CORRECTA, INCORRECTA, BLOQUEADA };

    explicit ClaveCorreccion(std::string ruta = ARCHIVO_CLAVE) : ruta_(std::move(ruta)) {
        cargar();
    }

    // Comprueba un intento. Al tercer fallo seguido queda bloqueada 30 s.
    Resultado verificar(const std::string& intento, int64_t ahoraMs) {
        if (bloqueada(ahoraMs)) return Resultado::BLOQUEADA;
        if (huella(intento) == huella_) {
            fallos_ = 0;
            return Resultado::CORRECTA;
        }
        if (++fallos_ >= CLAVE_INTENTOS) {
            fallos_ = 0;
            bloqueadaHastaMs_ = ahoraMs + CLAVE_MS_BLOQUEO;
            return Resultado::BLOQUEADA;
        }
        return Resultado::INCORRECTA;
    }

    bool bloqueada(int64_t ahoraMs) const { return ahoraMs < bloqueadaHastaMs_; }
    int segundosBloqueo(int64_t ahoraMs) const {
        return bloqueada(ahoraMs) ? (int)((bloqueadaHastaMs_ - ahoraMs + 999) / 1000) : 0;
    }
    int intentosRestantes() const { return CLAVE_INTENTOS - fallos_; }

    // Regla de una contrasena nueva: 4-20 caracteres visibles, sin espacios.
    static bool valida(const std::string& c, std::string& error) {
        if (c.size() < CLAVE_MIN_LETRAS || c.size() > CLAVE_MAX_LETRAS) {
            error = "La contrasena debe tener de " + std::to_string(CLAVE_MIN_LETRAS) +
                    " a " + std::to_string(CLAVE_MAX_LETRAS) + " caracteres.";
            return false;
        }
        for (char ch : c) {
            if (ch <= ' ' || ch > '~') {
                error = "Solo letras, numeros y simbolos, sin espacios.";
                return false;
            }
        }
        return true;
    }

    // Cambia la contrasena (la actual ya se verifico antes) y la guarda.
    bool cambiar(const std::string& nueva, std::string& error) {
        if (!valida(nueva, error)) return false;
        const uint64_t h = huella(nueva);
        std::ofstream f(ruta_, std::ios::trunc);
        if (!f) {
            error = "No se pudo guardar la contrasena en " + ruta_ + ".";
            return false;
        }
        char hex[17];
        std::snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)h);
        f << "BOLICHEIA-CLAVE-1 " << hex << "\n";
        if (!f) {
            error = "No se pudo guardar la contrasena en " + ruta_ + ".";
            return false;
        }
        huella_ = h;
        fallos_ = 0;
        return true;
    }

    // true si no hay archivo (o esta danado) y manda la contrasena inicial.
    bool esInicial() const { return inicial_; }

    // FNV-1a de 64 bits con sal fija: el archivo no guarda la contrasena.
    static uint64_t huella(const std::string& texto) {
        uint64_t h = 1469598103934665603ULL;
        const std::string conSal = "BolicheIA|" + texto + "|pista";
        for (unsigned char c : conSal) {
            h ^= c;
            h *= 1099511628211ULL;
        }
        return h;
    }

private:
    void cargar() {
        huella_ = huella(CLAVE_INICIAL);
        inicial_ = true;
        std::ifstream f(ruta_);
        std::string marca, hex;
        if (f >> marca >> hex && marca == "BOLICHEIA-CLAVE-1" && hex.size() == 16) {
            try {
                huella_ = std::stoull(hex, nullptr, 16);
                inicial_ = false;
            } catch (...) {
                huella_ = huella(CLAVE_INICIAL);
            }
        }
    }

    std::string ruta_;
    uint64_t huella_ = 0;
    bool inicial_ = true;
    int fallos_ = 0;
    int64_t bloqueadaHastaMs_ = 0;
};
