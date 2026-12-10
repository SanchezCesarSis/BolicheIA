#pragma once

#include "vision/tipos.h"

#include <onnxruntime_cxx_api.h>
#include <opencv2/core.hpp>
#include <optional>
#include <string>
#include <vector>

// Detector YOLO (ONNX Runtime). Encapsula la sesion, el proveedor CUDA y la
// decodificacion/NMS de la salida. El preprocesado de color se hace fuera:
// el detector recibe la imagen ya reducida y corregida.
class DetectorYolo {
public:
    explicit DetectorYolo(const std::string& rutaModelo, bool usarCuda = true);

    // frameEntrada: imagen BGR del tamano de entrada del modelo.
    // anchoOriginal/altoOriginal: tamano del cuadro real para escalar las cajas.
    std::vector<Deteccion> detectar(const cv::Mat& frameEntrada, int anchoOriginal,
                                    int altoOriginal, bool luzAzul);

    // Modelo de UNA sola clase (solo pinos, p. ej. pinos.onnx): recibe el
    // cuadro A COLOR completo, lo encaja sin deformar (letterbox gris 114,
    // como lo entrena Ultralytics) y devuelve las cajas como clase 1 (Bolo)
    // en coordenadas del cuadro.
    std::vector<Deteccion> detectarPinosColor(const cv::Mat& frameColor, float umbral);

    // Clases que da el modelo (3 en bolos.onnx, 1 en un modelo solo de pinos).
    int clases() const { return clases_; }

    int anchoEntrada() const { return anchoEntrada_; }
    int altoEntrada() const { return altoEntrada_; }
    const std::string& dispositivo() const { return dispositivo_; }
    double ultimoMs() const { return ultimoMs_; }

    // Ajuste de diagnostico: umbral propio para la bola. 0 = usar el de
    // configuracion.h. Sirve para medir cuanto margen tiene la deteccion.
    void setUmbralBola(float umbral) { umbralBola_ = umbral; }
    float umbralBola() const { return umbralBola_; }

private:
    Ort::Env env_;
    std::optional<Ort::Session> sesion_;
    Ort::MemoryInfo memoria_;
    std::string nombreEntrada_;
    std::string nombreSalida_;
    std::vector<int64_t> formaTensor_;
    cv::Mat blob_;
    cv::Mat lienzo_;
    int clases_ = 0;
    int anchoEntrada_ = 0;
    int altoEntrada_ = 0;
    double ultimoMs_ = 0.0;
    std::string dispositivo_ = "CPU";
    float umbralBola_ = 0.0f;
};
