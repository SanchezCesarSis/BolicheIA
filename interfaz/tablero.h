#pragma once

#include "interfaz/interfaz.h"
#include "marcador.h"

#include <array>
#include <ctime>
#include <opencv2/opencv.hpp>
#include <string>
#include <vector>

// ------------------------------------------------------------------
// Tablero fullscreen (rediseno 05/12/2026):
//   encabezado  logo.png a la izquierda; hora y fecha reales a la derecha
//   franja      aviso (TU TURNO / ESPERE / ...) con "Frame F - Tiro T"
//   tabla       fila en turno mas alta y brillante; posicion 1o 2o... junto
//               al total
//   pie         diagrama de pinos (en pie / caidos), "cayeron N" y
//               "N pinos en pie"
// ------------------------------------------------------------------
struct DatosTablero {
    AvisoPista aviso;           // aviso ya compuesto (prioridades)
    bool revisando = false;     // casilla naranja: tiro dudoso
    int pinosEnPie = -1;        // conteo validado (-1 = sin dato)
    int ultimoTiro = -1;        // pinos del ultimo tiro registrado
    std::array<int, 10> pinos;  // pino i+1: 1 en pie, 0 caido, -1 sin dato
    bool mapaListo = false;     // se sabe que pino es cual
    int modoLuz = -1;           // indicador discreto: 1 luz azul (color), 0 blanca (B/N)
    std::time_t ahora = 0;      // hora para el reloj (0 = hora actual)
    // Dos pistas en una PC (pista.h). nombrePista vacio = una sola pista.
    std::string nombrePista;    // "PISTA 1" (tecla N lo cambia), en el encabezado
    int teclado = -1;           // 1 = esta pista tiene el teclado (marco verde), 0 = no
    // Menu sobre el tablero (p. ej. elegir camara con V). Vacio = sin menu.
    std::string tituloMenu;
    std::vector<std::string> menu;
    DatosTablero() { pinos.fill(-1); }
};

// Posicion de cada jugador por total (1 = primero). Empates comparten puesto.
std::vector<int> posicionesPorTotal(const BowlingGame& juego);

// "14:27" y "Sabado 5 dic" (sin acentos: Hershey no los tiene).
std::string textoHora(const std::tm& t);
std::string textoFecha(const std::tm& t);

// Dibuja el tablero completo sobre lienzo (de cualquier tamano).
void dibujarTablero(cv::Mat& lienzo, const BowlingGame& juego, const DatosTablero& datos,
                    const cv::Mat& logo);
