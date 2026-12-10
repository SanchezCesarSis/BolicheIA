#pragma once

#include <cstdint>
#include <cstdlib>
#include <string>

// ------------------------------------------------------------------
// Contrasena para los atajos de teclado (R, ESC, C, Z, T, 0-9, ENTER,
// ESPACIO, P y L). Evita que un jugador cambie el marcador o pause la partida.
//
// - CADA atajo pide la clave: la pulsacion abre "CLAVE: ____", se teclea la
//   clave y ENTER, y si es correcta se ejecuta ese atajo y nada mas. El
//   siguiente atajo vuelve a pedirla.
// - Excepcion: un atajo que necesita una tecla mas (C y el valor nuevo)
//   llama a permitirSiguiente() y esa UNA tecla pasa sin clave.
// - ESC cancela la clave; RETROCESO borra el ultimo caracter.
// - Tras MAX_FALLOS claves incorrectas el teclado se bloquea MS_CASTIGO.
// - La clave sale de CLAVE_ATAJOS (configuracion.h) o de la variable de
//   entorno BOLICHEIA_CLAVE, que tiene prioridad (se pone en el .bat).
// ------------------------------------------------------------------
class ClaveAtajos {
public:
    static constexpr int64_t MS_ESCRIBIR = 15000;    // sin teclear: se cancela la clave
    static constexpr int64_t MS_CASTIGO = 30000;     // bloqueo tras muchos fallos
    static constexpr int MAX_FALLOS = 3;
    static constexpr size_t MAX_LARGO = 16;

    explicit ClaveAtajos(std::string clave) : clave_(std::move(clave)) {}

    // Clave efectiva: BOLICHEIA_CLAVE si existe y no esta vacia, si no la
    // de configuracion.h.
    static std::string claveConfigurada(const char* porDefecto) {
        const char* env = std::getenv("BOLICHEIA_CLAVE");
        if (env && *env) return std::string(env);
        return std::string(porDefecto ? porDefecto : "");
    }

    static bool esAtajo(int t) {
        switch (t) {
        case 27: case 13: case ' ':
        case 'r': case 'R': case 'c': case 'C': case 'z': case 'Z':
        case 't': case 'T': case 'p': case 'P': case 'l': case 'L':
            return true;
        default:
            return t >= '0' && t <= '9';
        }
    }

    // Recibe la tecla leida (o -1) y devuelve la que la aplicacion debe
    // atender (o -1 si se la quedo la clave o el teclado esta bloqueado).
    int filtrar(int tecla, int64_t ahoraMs) {
        mensaje_.clear();
        // Sin clave configurada no hay bloqueo.
        if (clave_.empty()) return tecla;

        if (pidiendo_ && ahoraMs - ultimaTeclaMs_ > MS_ESCRIBIR) cancelar();
        if (tecla < 0) return -1;

        if (ahoraMs < castigoHastaMs_) {
            if (esAtajo(tecla)) {
                const int64_t s = (castigoHastaMs_ - ahoraMs + 999) / 1000;
                mensaje_ = "Teclado bloqueado por claves incorrectas: espera " +
                           std::to_string(s) + " s";
            }
            return -1;
        }

        // Una sola tecla permitida por el atajo anterior (p. ej. el valor de C).
        if (paseHastaMs_ > 0) {
            const bool vale = ahoraMs <= paseHastaMs_;
            paseHastaMs_ = 0;
            if (vale) return tecla;
        }

        if (!pidiendo_) {
            if (!esAtajo(tecla)) return -1;
            pidiendo_ = true;
            pendiente_ = tecla;
            escrito_.clear();
            ultimaTeclaMs_ = ahoraMs;
            return -1;
        }

        // Escribiendo la clave
        ultimaTeclaMs_ = ahoraMs;
        if (tecla == 27) {
            cancelar();
            mensaje_ = "Clave cancelada";
            return -1;
        }
        if (tecla == 8 || tecla == 127) {
            if (!escrito_.empty()) escrito_.pop_back();
            return -1;
        }
        if (tecla == 13 || tecla == 10) {
            if (escrito_ == clave_) {
                const int t = pendiente_;
                cancelar();
                fallos_ = 0;
                mensaje_ = "Clave correcta";
                return t;
            }
            cancelar();
            ++fallos_;
            if (fallos_ >= MAX_FALLOS) {
                fallos_ = 0;
                castigoHastaMs_ = ahoraMs + MS_CASTIGO;
                mensaje_ = "Clave incorrecta: teclado bloqueado 30 s";
            } else {
                mensaje_ = "Clave incorrecta";
            }
            return -1;
        }
        if (tecla >= 32 && tecla < 127 && escrito_.size() < MAX_LARGO)
            escrito_ += (char)tecla;
        return -1;
    }

    bool pidiendo() const { return pidiendo_; }
    // Hay clave configurada (si no, los atajos funcionan como antes).
    bool activa() const { return !clave_.empty(); }
    // Deja pasar sin clave la PROXIMA tecla, durante ms (flujos de dos teclas).
    void permitirSiguiente(int64_t ahoraMs, int64_t ms) { paseHastaMs_ = ahoraMs + ms; }

    // Texto para la banda de aviso mientras se pide la clave.
    std::string texto() const {
        if (!pidiendo_) return "";
        return "CLAVE: " + std::string(escrito_.size(), '*') + "_   (ENTER acepta, ESC cancela)";
    }
    // Mensaje de la ultima llamada a filtrar (correcta / incorrecta / bloqueo).
    const std::string& mensaje() const { return mensaje_; }

private:
    void cancelar() {
        pidiendo_ = false;
        pendiente_ = -1;
        escrito_.clear();
    }

    std::string clave_;
    bool pidiendo_ = false;
    int pendiente_ = -1;
    std::string escrito_;
    int64_t ultimaTeclaMs_ = 0;
    int64_t paseHastaMs_ = 0;
    int64_t castigoHastaMs_ = 0;
    int fallos_ = 0;
    std::string mensaje_;
};
