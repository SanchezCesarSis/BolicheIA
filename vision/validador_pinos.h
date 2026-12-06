#pragma once

#include "configuracion.h"

#include <opencv2/core.hpp>
#include <cstdint>
#include <vector>

// ------------------------------------------------------------------
// Validacion temporal de pinos
// Un pino solo se cuenta si la IA lo detecta de forma continua durante
// 0.5 segundos. Asi se evita contar pinos de mas por falsos positivos.
// El conteo se limita a 10 pinos.
// ------------------------------------------------------------------
class ValidadorPinos {
public:
    static constexpr int MAX_PINOS = 10;
    static constexpr int64_t MS_VALIDACION = 500;    // 0.5 s para dar el pino por bueno
    static constexpr int64_t MS_PERDIDA = 1300;      // sin verse 1.3 s -> se descarta (cayo)
    static constexpr int64_t MS_PERDIDA_CANDIDATO = 1200; // candidato sin confirmar
    static constexpr int64_t MS_HUECO = 700;         // hueco maximo para seguir validando
    // Con un tiro en curso un pino que desaparece es un pino derribado: no
    // se le aplica la tolerancia larga. Solo se esperan 250 ms (5-6 cuadros)
    // para descartar un parpadeo de deteccion.
    static constexpr int64_t MS_CAIDA_TIRO = 250;

    // Deck de la maquina (version-5): un pino "sube" si su base se eleva al
    // menos esta fraccion de su alto sin cambiar de ancho (sigue derecho).
    // Un pino derribado se inclina o se va de lado; el que levanta el deck
    // sube en vertical. Los que suben se cuentan juntos si desaparecen
    // dentro de MS_LEVANTADOS_JUNTOS.
    static constexpr double FRAC_SUBIDA = 0.06;
    static constexpr int64_t MS_LEVANTADOS_JUNTOS = 600;

    struct Pino {
        cv::Rect box;
        int64_t primeraVezMs = 0;
        int64_t ultimaVezMs = 0;
        int64_t ultimaVistaIAms = 0; // ultima vez que YOLO lo vio de verdad
        int64_t vistoMs = 0;        // tiempo real que lleva detectado
        bool confirmado = false;    // ya valido los 0.5 s: cuenta como pino
        float progreso = 0.0f;      // 0..1 de la validacion
        // Posicion de reposo (base y ancho), promediada mientras el pino esta
        // quieto. Sirve para ver si el deck lo esta subiendo.
        float baseReposo = -1.0f;
        float anchoReposo = 0.0f;
        float altoReposo = 0.0f;
        bool subiendo = false;      // ultima vista: subia derecho (deck)
        bool tapado = false;        // se sostiene porque otro pino lo tapa
    };

    // detecciones: cajas de la clase "Bolo" del cuadro actual.
    // pausar = true durante el barrido: la barra tapa los pinos y no se
    // deben descartar por no verlos.
    int actualizar(const std::vector<cv::Rect>& detecciones, int64_t ahoraMs,
                   bool pausar = false);

    // Pinos validados (0.5 s) que siguen en pie
    int enPie() const;

    // Pinos que se estan validando (aun no llegan a 0.5 s)
    int validando() const;

    // Pinos confirmados vistos hace muy poco (sin la tolerancia de 1.3 s).
    // Es la medida fiable del rack en el momento en que entra la barra: los
    // pinos caidos dejan de verse y no se cuentan, aunque sigan en la lista.
    int enPieRecientes(int64_t ahoraMs, int64_t ventanaMs = MS_CAIDA) const;

    // Igual que enPieRecientes pero con la ventana corta de tiro. Se usa
    // mientras hay bola en juego: un pino que deja de verse tras el tiro se
    // cuenta como derribado sin esperar la tolerancia larga.
    int enPieRecientesTiro(int64_t ahoraMs) const;

    // Pinos confirmados que dejaron de verse (hace mas de MS_CAIDA_TIRO y
    // siguen en la lista) y que en su ultima vista subian derechos, contados
    // en el grupo mas grande que desaparecio dentro de MS_LEVANTADOS_JUNTOS.
    // Es el deck levantando el rack. Devuelve 0 si son menos de 2.
    int levantadosPorMaquina(int64_t ahoraMs) const;

    const std::vector<Pino>& pines() const { return pines_; }

    // Instante de la ultima vez que YOLO vio cualquier pino.
    // 0 = todavia no se ha visto ninguno.
    // Se guarda aparte de la lista porque, si la barra tapa los pinos mas de
    // la tolerancia, la lista queda vacia y aun asi hay que saber cuando se
    // vieron por ultima vez (lo usa el cierre rapido del barrido).
    int64_t ultimaVistaMs() const;

private:
    static cv::Point2f centro(const cv::Rect& r);
    static double iou(const cv::Rect& a, const cv::Rect& b);
    static double contencion(const cv::Rect& a, const cv::Rect& b);

    // Dos cajas que representan el mismo pino fisico. Un pino puede partirse
    // en dos detecciones: la mitad superior contenida en la caja completa, o
    // dos mitades apiladas (arriba/abajo) de tamano parecido. Esos casos se
    // unen; dos pinos vecinos de distinta profundidad (uno mas alto y mucho
    // mas estrecho) no.
    static bool mismoPino(const cv::Rect& a, const cv::Rect& b);

    // Suma el tiempo real transcurrido desde la ultima vista. Si el hueco es
    // grande (el pino desaparecio) se reinicia: no se valida un pino sumando
    // apariciones sueltas separadas por segundos.
    static void sumarPresencia(Pino& p, int64_t ahoraMs);

    // Compara la caja actual con la de reposo: marca si sube derecho y, si
    // esta quieto, actualiza el reposo.
    static void medirSubida(Pino& p);

    std::vector<Pino> pines_;
    int64_t ultimaVistaGlobalMs_ = 0;   // ultima vez que se vio cualquier pino
};
