#pragma once

#include <opencv2/opencv.hpp>
#include <vector>

// Datos de color calculados una sola vez por cuadro. Evita repetir el split y
// la comprobacion de blanco y negro en cada detector.
struct InfoGris {
    std::vector<cv::Mat> canales;  // B, G, R cuando la entrada es de 3 canales
    cv::Mat gris;                  // luminancia usada por las ramas en blanco y negro
    bool esBlancoYNegro = false;
    bool valida = false;
};

// Analiza la imagen una vez. Si se sabe de antemano que la camara esta en
// blanco y negro, forzarBlancoYNegro evita el split y la comparacion de canales.
InfoGris analizarGris(const cv::Mat& bgr, bool forzarBlancoYNegro = false);

// Franjas del cuello del pino, en color (R - G) o en blanco y negro (Black-Hat).
std::vector<cv::Rect> detectarFranjasCuello(const cv::Mat& bgr);
std::vector<cv::Rect> detectarFranjasCuello(const cv::Mat& bgr, const InfoGris& info);

// Barra de barrido: rayas magenta, cuerpo azul o banda oscura horizontal (B/N).
bool detectarBarra(const cv::Mat& bgr, cv::Rect& barra);
bool detectarBarra(const cv::Mat& bgr, cv::Rect& barra, const InfoGris& info);

// Caja compatible con un pino en pie dentro de la pista. Rechaza las cajas
// tumbadas (aspecto casi cuadrado), las gigantes/mezcladas y las que caen en
// la parte alta del cuadro (maquina y fondo). Es el filtro que elimina los
// "pinos fantasma" que YOLO inventa sobre la pista vacia o en la maquina.
bool cajaPinoPlausible(const cv::Rect& caja, int anchoCuadro, int altoCuadro);

// Fraccion del alto por encima de la cual la base de una caja no puede ser un
// pino en pie (fondo, maquina). PINO_BASE_MIN o BOLICHEIA_PINO_BASE_MIN.
double limiteBasePino();

// Caja compatible con la bola: proporcion casi cuadrada y tamano razonable.
// Aplica despues de bajar el umbral de confianza de la bola, para que una
// caja enorme o una franja alargada no armen un tiro.
bool cajaBolaPlausible(const cv::Rect& caja, int anchoCuadro, int altoCuadro);

// Corrige el dominante azul de las luces LED antes de la inferencia.
// Si la imagen no tiene dominante azul devuelve la misma imagen (sin copia).
// luzAzulPista: la pista esta iluminada en azul segun el cuadro A COLOR (la
// camara en B/N pierde el tinte). Aclara las sombras antes de la deteccion.
cv::Mat prepararParaIA(const cv::Mat& frame, bool& luzAzul, bool luzAzulPista = false);
