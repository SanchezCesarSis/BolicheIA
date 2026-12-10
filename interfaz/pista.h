#pragma once

#include "configuracion.h"

#include <cstdlib>
#include <fstream>
#include <string>

// ------------------------------------------------------------------
// Identidad de la pista cuando una PC atiende 2 pistas (un proceso por
// pista, ver NUMERO_PISTAS en configuracion.h).
//
// - La Pista 1 es el programa que abre el operador; ella abre la Pista 2
//   con la variable de entorno BOLICHEIA_PISTA=2.
// - Cada pista tiene sus propias ventanas ("Tablero - Boliche IA - Pista 2")
//   y sus propios archivos (luz, nombre, camara). La Pista 1 usa los mismos
//   nombres de siempre; la Pista 2 les antepone "pista2_".
// - La contrasena (clave_atajos.txt) es una sola para las dos.
// ------------------------------------------------------------------
namespace pista {

inline int leerEntero(const char* variable, int porDefecto) {
    const char* v = std::getenv(variable);
    if (!v || !*v) return porDefecto;
    const int n = std::atoi(v);
    return n > 0 ? n : porDefecto;
}

// Cuantas pistas atiende esta PC (1 o 2).
inline int cantidad() {
    static const int n = [] {
        const int c = leerEntero("BOLICHEIA_PISTAS", NUMERO_PISTAS);
        return c >= 2 ? 2 : 1;
    }();
    return n;
}

inline bool varias() { return cantidad() > 1; }

// Numero de esta pista (1 o 2). Se fija la primera vez que se pide.
inline int numero() {
    static const int n = [] {
        const int p = leerEntero("BOLICHEIA_PISTA", 1);
        return (p >= 2 && cantidad() >= 2) ? 2 : 1;
    }();
    return n;
}

inline int otra() { return numero() == 1 ? 2 : 1; }

// Titulo de una ventana: "Tablero - Boliche IA" con una pista,
// "Tablero - Boliche IA - Pista 2" con dos.
inline std::string tituloDe(const std::string& base, int n) {
    std::string t = base + " - Boliche IA";
    if (varias()) t += " - Pista " + std::to_string(n);
    return t;
}
inline std::string titulo(const std::string& base) { return tituloDe(base, numero()); }

#ifdef _WIN32
// Los titulos son ASCII: la conversion a UTF-16 es directa.
inline std::wstring ancho(const std::string& s) { return std::wstring(s.begin(), s.end()); }
#endif

// Archivo propio de la pista n: "luz_pista.txt" o "pista2_luz_pista.txt".
inline std::string archivoDe(const std::string& nombre, int n) {
    return n <= 1 ? nombre : "pista" + std::to_string(n) + "_" + nombre;
}
inline std::string archivo(const std::string& nombre) { return archivoDe(nombre, numero()); }

// ---------------- Nombre de la pista (tecla N) ----------------
constexpr size_t MAX_NOMBRE = 12;
constexpr const char* ARCHIVO_NOMBRE = "nombre_pista.txt";

inline std::string nombrePorDefecto(int n) { return "PISTA " + std::to_string(n); }

inline std::string leerNombreDe(int n) {
    std::ifstream f(archivoDe(ARCHIVO_NOMBRE, n));
    std::string s;
    if (f && std::getline(f, s)) {
        while (!s.empty() && (s.back() == '\r' || s.back() == ' ')) s.pop_back();
        if (!s.empty()) return s;
    }
    return nombrePorDefecto(n);
}
inline std::string leerNombre() { return leerNombreDe(numero()); }

inline bool guardarNombre(const std::string& nombre) {
    std::ofstream f(archivo(ARCHIVO_NOMBRE), std::ios::trunc);
    f << nombre << "\n";
    return (bool)f;
}

// Caracter aceptado en el nombre de la pista (A-Z en mayusculas, 0-9 y
// espacio), o 0 si no se acepta.
inline char caracterNombre(int tecla) {
    if (tecla >= 'a' && tecla <= 'z') return (char)(tecla - 'a' + 'A');
    if ((tecla >= 'A' && tecla <= 'Z') || (tecla >= '0' && tecla <= '9') || tecla == ' ')
        return (char)tecla;
    return 0;
}

// Escritura del nombre nuevo de la pista. procesar() devuelve 1 al aceptar
// (ENTER con texto), -1 al cancelar (ESC) y 0 mientras se escribe.
class EntradaNombre {
public:
    void empezar() { texto_.clear(); activa_ = true; }
    bool activa() const { return activa_; }
    const std::string& texto() const { return texto_; }
    int procesar(int tecla) {
        if (!activa_ || tecla < 0) return 0;
        if (tecla == 27) { activa_ = false; return -1; }
        if (tecla == 13 || tecla == 10) {
            // Sin espacios sobrantes; vacio no se acepta.
            while (!texto_.empty() && texto_.back() == ' ') texto_.pop_back();
            if (texto_.empty()) return 0;
            activa_ = false;
            return 1;
        }
        if (tecla == 8 || tecla == 127) {
            if (!texto_.empty()) texto_.pop_back();
            return 0;
        }
        const char c = caracterNombre(tecla);
        if (c == 0 || texto_.size() >= MAX_NOMBRE) return 0;
        if (c == ' ' && (texto_.empty() || texto_.back() == ' ')) return 0;
        texto_ += c;
        return 0;
    }

private:
    std::string texto_;
    bool activa_ = false;
};

} // namespace pista
