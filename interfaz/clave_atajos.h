#pragma once

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <string>

// ------------------------------------------------------------------
// Contrasena para los atajos de teclado (R, ESC, C, Z, T, 0-9, ENTER,
// ESPACIO, P, L, N y V). TAB (cambiar de pista) no la pide. Evita que un jugador cambie el marcador o pause la partida.
//
// - CADA atajo pide la clave: la pulsacion abre "CLAVE: ____", se teclea la
//   clave y ENTER, y si es correcta se ejecuta ese atajo y nada mas. El
//   siguiente atajo vuelve a pedirla.
// - Excepcion: un atajo que necesita una tecla mas (C y el valor nuevo)
//   llama a permitirSiguiente() y esa UNA tecla pasa sin clave.
// - ESC cancela la clave; RETROCESO borra el ultimo caracter.
// - Tras MAX_FALLOS claves incorrectas el teclado se bloquea MS_CASTIGO.
// - Cambiar la clave sin tocar codigo: Ctrl+K (o Shift+K). Pide la clave
//   actual, luego la nueva dos veces (minimo 4 caracteres) y la guarda en
//   clave_atajos.txt junto al .exe.
// - La clave sale de clave_atajos.txt; si no existe, de la variable de
//   entorno BOLICHEIA_CLAVE (en el .bat) y si no, de CLAVE_ATAJOS.
// - Con 2 pistas el archivo es el mismo: antes de pedir la clave se vuelve a
//   leer, asi un cambio hecho en una pista vale tambien en la otra.
// ------------------------------------------------------------------
class ClaveAtajos {
public:
    static constexpr int64_t MS_ESCRIBIR = 15000;    // sin teclear: se cancela la clave
    static constexpr int64_t MS_CASTIGO = 30000;     // bloqueo tras muchos fallos
    static constexpr int MAX_FALLOS = 3;
    static constexpr size_t MAX_LARGO = 16;
    static constexpr size_t MIN_LARGO = 4;
    static constexpr int TECLA_CAMBIO = 11;          // Ctrl+K
    static constexpr const char* ARCHIVO = "clave_atajos.txt";

    // archivo: donde se guarda la clave cambiada con Ctrl+K ("" = no guardar).
    explicit ClaveAtajos(std::string clave, std::string archivo = "")
        : clave_(std::move(clave)), archivo_(std::move(archivo)) {}

    // Clave efectiva: clave_atajos.txt, si no BOLICHEIA_CLAVE, si no la de
    // configuracion.h.
    static std::string claveConfigurada(const char* porDefecto) {
        {
            std::ifstream f(ARCHIVO);
            std::string c;
            if (f && std::getline(f, c)) {
                while (!c.empty() && (c.back() == '\r' || c.back() == ' ')) c.pop_back();
                if (!c.empty()) return c;
            }
        }
        const char* env = std::getenv("BOLICHEIA_CLAVE");
        if (env && *env) return std::string(env);
        return std::string(porDefecto ? porDefecto : "");
    }

    static bool esAtajo(int t) {
        switch (t) {
        case 27: case 13: case ' ':
        case 'r': case 'R': case 'c': case 'C': case 'z': case 'Z':
        case 't': case 'T': case 'p': case 'P': case 'l': case 'L':
        case 'n': case 'N': case 'v': case 'V':
        case TECLA_CAMBIO: case 'K':
            return true;
        default:
            return t >= '0' && t <= '9';
        }
    }

    // Recibe la tecla leida (o -1) y devuelve la que la aplicacion debe
    // atender (o -1 si se la quedo la clave o el teclado esta bloqueado).
    int filtrar(int tecla, int64_t ahoraMs) {
        mensaje_.clear();
        if (cambio_ > 0) return escribirNueva(tecla, ahoraMs);
        // Sin clave configurada no hay bloqueo (salvo para poner una).
        if (clave_.empty()) {
            if (esCambio(tecla)) empezarCambio(ahoraMs);
            return esCambio(tecla) ? -1 : tecla;
        }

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
            recargar();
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
                if (esCambio(t)) {
                    empezarCambio(ahoraMs);
                    return -1;
                }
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

    bool pidiendo() const { return pidiendo_ || cambio_ > 0; }
    const std::string& clave() const { return clave_; }
    // Hay clave configurada (si no, los atajos funcionan como antes).
    bool activa() const { return !clave_.empty(); }
    // Deja pasar sin clave la PROXIMA tecla, durante ms (flujos de dos teclas).
    void permitirSiguiente(int64_t ahoraMs, int64_t ms) { paseHastaMs_ = ahoraMs + ms; }

    // Texto para la banda de aviso mientras se pide la clave.
    std::string texto() const {
        const std::string puntos = std::string(escrito_.size(), '*') + "_";
        if (cambio_ == 1) return "NUEVA CLAVE: " + puntos + "   (min 4, ENTER, ESC cancela)";
        if (cambio_ == 2) return "REPITE LA NUEVA CLAVE: " + puntos + "   (ENTER)";
        if (!pidiendo_) return "";
        return "CLAVE: " + std::string(escrito_.size(), '*') + "_   (ENTER acepta, ESC cancela)";
    }
    // Mensaje de la ultima llamada a filtrar (correcta / incorrecta / bloqueo).
    const std::string& mensaje() const { return mensaje_; }

private:
    static bool esCambio(int t) { return t == TECLA_CAMBIO || t == 'K'; }

    void empezarCambio(int64_t ahoraMs) {
        cambio_ = 1;
        escrito_.clear();
        nueva_.clear();
        ultimaTeclaMs_ = ahoraMs;
    }

    // Escribiendo la clave nueva (dos veces). Nunca deja pasar teclas.
    int escribirNueva(int tecla, int64_t ahoraMs) {
        if (ahoraMs - ultimaTeclaMs_ > MS_ESCRIBIR) {
            cambio_ = 0;
            escrito_.clear();
            mensaje_ = "Cambio de clave cancelado (tiempo)";
            return -1;
        }
        if (tecla < 0) return -1;
        ultimaTeclaMs_ = ahoraMs;
        if (tecla == 27) {
            cambio_ = 0;
            escrito_.clear();
            mensaje_ = "Cambio de clave cancelado";
        } else if (tecla == 8 || tecla == 127) {
            if (!escrito_.empty()) escrito_.pop_back();
        } else if (tecla == 13 || tecla == 10) {
            if (cambio_ == 1) {
                if (escrito_.size() < MIN_LARGO) {
                    mensaje_ = "La clave debe tener al menos 4 caracteres";
                    escrito_.clear();
                } else {
                    nueva_ = escrito_;
                    escrito_.clear();
                    cambio_ = 2;
                }
            } else {
                if (escrito_ == nueva_) {
                    clave_ = nueva_;
                    bool guardada = true;
                    if (!archivo_.empty()) {
                        std::ofstream f(archivo_, std::ios::trunc);
                        f << clave_ << "\n";
                        guardada = (bool)f;
                    }
                    mensaje_ = guardada ? "Clave cambiada y guardada"
                                        : "Clave cambiada (no se pudo guardar el archivo)";
                } else {
                    mensaje_ = "Las claves no coinciden: no se cambio";
                }
                cambio_ = 0;
                escrito_.clear();
                nueva_.clear();
            }
        } else if (tecla >= 32 && tecla < 127 && escrito_.size() < MAX_LARGO) {
            escrito_ += (char)tecla;
        }
        return -1;
    }

    // La otra pista pudo cambiar la clave (mismo archivo).
    void recargar() {
        if (archivo_.empty()) return;
        std::ifstream f(archivo_);
        std::string c;
        if (f && std::getline(f, c)) {
            while (!c.empty() && (c.back() == '\r' || c.back() == ' ')) c.pop_back();
            if (!c.empty()) clave_ = c;
        }
    }

    void cancelar() {
        pidiendo_ = false;
        pendiente_ = -1;
        escrito_.clear();
    }

    std::string clave_;
    std::string archivo_;
    int cambio_ = 0;          // 1 = escribiendo la nueva, 2 = repitiendola
    std::string nueva_;
    bool pidiendo_ = false;
    int pendiente_ = -1;
    std::string escrito_;
    int64_t ultimaTeclaMs_ = 0;
    int64_t paseHastaMs_ = 0;
    int64_t castigoHastaMs_ = 0;
    int fallos_ = 0;
    std::string mensaje_;
};
