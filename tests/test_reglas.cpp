// Pruebas de reglas y conteo de pinos, sin camara ni modelo.
//
// Simulan cuadros de 33 ms para SeguimientoTiros y partidas completas para
// el marcador. No sustituyen la validacion con videos reales (README §8):
// comprueban que la logica cuenta lo que se le da y que el marcador no
// fabrica puntos.
//
// Uso: test_reglas.exe  -> imprime cada caso y devuelve 0 si todo pasa.

#include "interfaz/aviso_pista.h"
#include "marcador.h"
#include "vision/detector_barra.h"
#include "vision/oclusion.h"
#include "vision/preprocesado.h"
#include "vision/seguimiento_tiros.h"
#include "vision/validador_pinos.h"
#include "vision/verificador_acomodo.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {

int fallos = 0;

void comprobar(bool ok, const std::string& caso, const std::string& detalle) {
    std::printf("[%s] %s  %s\n", ok ? " OK " : "FALLA", caso.c_str(), detalle.c_str());
    if (!ok) ++fallos;
}

// ------------------------------------------------------------------
// Simulador de un tiro
// ------------------------------------------------------------------
struct Simulador {
    SeguimientoTiros s;
    int64_t t = 1000;
    int maxEnPie = 10;
    int pieCache = -1;
    int registrado = -1;

    // Un cuadro: "vistos" son los pinos que la IA ve ahora (rack y conteo
    // corto iguales, como cuando la escena esta quieta).
    bool pausa = false;   // pausa de acomodo de la aplicacion
    int levantados = -1;  // pinos que el deck subio (validador), -1 = sin dato

    int cuadro(int vistos, bool bola = false, bool barra = false, int rack = -1,
               int64_t msUltimoPino = 0) {
        t += 33;
        const int r = s.actualizar(vistos, bola, barra, t, rack >= 0 ? rack : vistos, vistos,
                                   msUltimoPino, maxEnPie, pausa, pieCache, levantados);
        if (r >= 0 && registrado < 0) registrado = r;
        return r;
    }
    void quieto(int vistos, int cuadros) {
        for (int i = 0; i < cuadros; ++i) cuadro(vistos);
    }
    void bola(int vistos) {
        for (int i = 0; i < 3; ++i) cuadro(vistos, true);
    }
};

// Rack estable -> bola -> quedan "despues" a la vista hasta que se registre.
int tiroSimple(int antes, int despues, int maxEnPie = 10, int pieCache = -1) {
    Simulador sim;
    sim.maxEnPie = maxEnPie;
    sim.pieCache = pieCache;
    sim.quieto(antes, 60);
    sim.bola(antes);
    for (int i = 0; i < 150 && sim.registrado < 0; ++i) sim.cuadro(despues);
    return sim.registrado;
}

void pruebasSeguimiento() {
    std::printf("\n== Seguimiento de tiros (conteo de caidos) ==\n");

    int r = tiroSimple(10, 6);
    comprobar(r == 4, "IA ve 10/10, caen 4", "registra " + std::to_string(r) + " (esperado 4)");

    r = tiroSimple(10, 0);
    comprobar(r == 10, "IA ve 10/10, caen 10 (strike)",
              "registra " + std::to_string(r) + " (esperado 10)");

    // Antes: base forzada a 10 -> 10 - 6 = 4 caidos (inventaba 3).
    r = tiroSimple(7, 6);
    comprobar(r == 1, "IA ve 7/10, cae 1 visible", "registra " + std::to_string(r) + " (esperado 1)");

    // Caso F1 del README: 1 pino en pie que la IA nunca ve. Antes: strike.
    r = tiroSimple(9, 0);
    comprobar(r == 9, "IA ve 9/10, caen 9, queda 1 oculto",
              "registra " + std::to_string(r) + " (esperado 9, antes 10)");

    // Segundo tiro: cache 4 en pie, la IA ve 3, cae 1. Antes: 4 - 2 = 2.
    r = tiroSimple(3, 2, 4, 4);
    comprobar(r == 1, "2do tiro, cache 4, IA ve 3, cae 1",
              "registra " + std::to_string(r) + " (esperado 1, antes 2)");

    // Segundo tiro: la IA ve un pino fantasma (5 con cache 4): el tope manda.
    r = tiroSimple(5, 0, 4, 4);
    comprobar(r == 4, "2do tiro, cache 4, IA ve 5 (fantasma), caen todos",
              "registra " + std::to_string(r) + " (esperado 4, tope del cache)");

    // Parpadeo antes del tiro: el conteo corto baja a 8 a ratos, pero el
    // rack de la ventana MS_RACK sigue en 10. La base debe quedar en 10.
    {
        Simulador sim;
        for (int i = 0; i < 60; ++i) sim.cuadro(i % 3 == 0 ? 8 : 10, false, false, 10);
        sim.bola(10);
        for (int i = 0; i < 150 && sim.registrado < 0; ++i) sim.cuadro(7);
        comprobar(sim.registrado == 3, "Parpadeo 10/8 antes del tiro, caen 3",
                  "registra " + std::to_string(sim.registrado) + " (esperado 3)");
    }

    // Canaleta: la bola pasa, no cae nada, baja la barra.
    {
        Simulador sim;
        sim.quieto(10, 60);
        sim.bola(10);
        sim.quieto(10, 60);   // 2 s sin bola
        for (int i = 0; i < 10 && sim.registrado < 0; ++i) sim.cuadro(10, false, true);
        comprobar(sim.registrado == 0, "Canaleta (bola, barra, sin caida)",
                  "registra " + std::to_string(sim.registrado) + " (esperado 0)");
    }

    // La barra llega antes de que la caida se estabilice: el cierre por
    // barra usa la misma base medida. IA ve 8/10, quedan 5 visibles -> 3.
    {
        Simulador sim;
        sim.quieto(8, 60);
        sim.bola(8);
        for (int i = 0; i < 10; ++i) sim.cuadro(5);   // 330 ms: aun no estable
        for (int i = 0; i < 10 && sim.registrado < 0; ++i)
            sim.cuadro(5, false, true, 5, 2000);      // barra tapa los pinos
        comprobar(sim.registrado == 3, "Cierre por barra, IA ve 8/10, quedan 5",
                  "registra " + std::to_string(sim.registrado) + " (esperado 3, antes 5)");
    }
}

void pruebasCasosLimite() {
    std::printf("\n== Casos limite del flujo ==\n");

    // Tiro manual con una caida aun sin estabilizar: la vision no debe
    // registrarlo despues (antes se sumaba dos veces).
    {
        Simulador sim;
        sim.quieto(10, 60);
        sim.bola(10);
        for (int i = 0; i < 10; ++i) sim.cuadro(4);   // cae, aun no estable
        sim.s.tiroManual(sim.t, 4);                    // el operador teclea 6
        for (int i = 0; i < 150 && sim.registrado < 0; ++i) sim.cuadro(4);
        comprobar(sim.registrado < 0, "Tiro manual: la vision no lo registra otra vez",
                  "registro de la vision=" + std::to_string(sim.registrado) + " (esperado ninguno)");
    }

    // Pausa del primer tiro iniciada antes de que la caida se estabilice y
    // la barra no cierra el tiro: al terminar la pausa se registra.
    {
        Simulador sim;
        sim.quieto(10, 60);
        sim.bola(10);
        for (int i = 0; i < 10; ++i) sim.cuadro(6);   // caen 4, aun no estable
        sim.pausa = true;
        for (int i = 0; i < 420; ++i) sim.cuadro(6);  // ~14 s de pausa sin barra
        sim.pausa = false;
        sim.cuadro(10);                                // la maquina ya recoloco
        comprobar(sim.registrado == 4 && sim.s.registroAlReanudar(),
                  "Tiro pendiente al terminar la pausa",
                  "registra " + std::to_string(sim.registrado) + " (esperado 4, antes se perdia)");
    }

    // Cache del primer tiro con la barra no vista: el cambio de turno queda
    // pendiente y el siguiente jugador tira. El cache debe ser del jugador
    // que tiro (B), no del anterior (A).
    {
        BowlingGame g({"A", "B"});
        CachePrimerTiro cache;
        std::string m;
        registrarConCache(g, cache, 10, false, m);   // A: strike, barra no vista
        registrarConCache(g, cache, 7, false, m);    // B: primer tiro (7)
        g.confirmarCambioTurno();                    // ahora si se ve la barra
        const int tope = cache.pieParaTiroActual(g);
        comprobar(cache.jugador == 1 && tope == 3,
                  "Cache con cambio de turno pendiente",
                  "cache de jugador " + std::to_string(cache.jugador) + ", tope " +
                      std::to_string(tope) + " (esperado jugador 1, tope 3)");
    }

    // Cache tambien en tiros manuales.
    {
        BowlingGame g({"A", "B"});
        CachePrimerTiro cache;
        std::string m;
        registrarConCache(g, cache, 6, true, m);
        const int tope = cache.pieParaTiroActual(g);
        comprobar(tope == 4, "Cache tras primer tiro manual",
                  "tope " + std::to_string(tope) + " (esperado 4)");
    }
}

void pruebasSinBola() {
    std::printf("\n== Tiro sin bola detectada (caso jugador b, 04/12) ==\n");

    // La IA no ve la bola: caen 6 de 10 y el conteo se queda en 4. Antes se
    // esperaba a la barra; ahora se registra al quedar quieto.
    {
        Simulador sim;
        sim.quieto(10, 60);
        for (int i = 0; i < 150 && sim.registrado < 0; ++i) sim.cuadro(4);
        comprobar(sim.registrado == 6, "Sin bola: caen 6, quedan 4",
                  "registra " + std::to_string(sim.registrado) + " (esperado 6; antes esperaba a la barra)");
    }

    // Un solo pino que deja de verse sin bola NO se registra solo (puede ser
    // un parpadeo): espera a la barra.
    {
        Simulador sim;
        sim.quieto(10, 60);
        for (int i = 0; i < 150; ++i) sim.cuadro(9);
        comprobar(sim.registrado < 0, "Sin bola: desaparece 1 pino, sin barra",
                  "registro=" + std::to_string(sim.registrado) + " (esperado ninguno)");
    }

    // Sin bola y la barra llega cuando ya tapa los pinos y la IA ve un pino
    // de la maquina (1 en pie). La foto valida es el ultimo conteo quieto.
    {
        Simulador sim;
        sim.quieto(10, 60);
        for (int i = 0; i < 30; ++i) sim.cuadro(9);    // cae 1 (sin bola), quieto 1 s
        for (int i = 0; i < 5; ++i) sim.cuadro(1);     // la barra ya tapa, aun no detectada
        for (int i = 0; i < 10 && sim.registrado < 0; ++i) sim.cuadro(1, false, true);
        comprobar(sim.registrado == 1, "Sin bola, barra tardia + pino de la maquina",
                  "registra " + std::to_string(sim.registrado) + " (esperado 1, antes 9)");
    }
}

void pruebasTiroNulo() {
    std::printf("\n== Tiro nulo + ciclo de la maquina (caso jugador d, 04/12) ==\n");

    // La bola pasa sin tocar nada; 3 s despues el deck se lleva los 10
    // pinos. Antes: strike (10). Ahora: tiro nulo (0).
    {
        Simulador sim;
        sim.quieto(10, 60);
        sim.bola(10);
        for (int i = 0; i < 90; ++i) sim.cuadro(10);   // 3 s sin caida
        for (int i = 0; i < 150 && sim.registrado < 0; ++i) sim.cuadro(0, false, false, 0, 2000);
        comprobar(sim.registrado == 0, "Nulo: la maquina levanta los pinos 3 s despues",
                  "registra " + std::to_string(sim.registrado) + " (esperado 0, antes 10)");
    }

    // Igual, pero lo que tapa los pinos es la barra.
    {
        Simulador sim;
        sim.quieto(10, 60);
        sim.bola(10);
        for (int i = 0; i < 90; ++i) sim.cuadro(10);
        for (int i = 0; i < 30 && sim.registrado < 0; ++i) sim.cuadro(0, false, true, 0, 2000);
        comprobar(sim.registrado == 0, "Nulo: la barra tapa los pinos 3 s despues",
                  "registra " + std::to_string(sim.registrado) + " (esperado 0)");
    }

    // Nulo y la pausa del primer tiro empieza antes de que se vea la caida:
    // al terminar la pausa se registra 0, no 10.
    {
        Simulador sim;
        sim.quieto(10, 60);
        sim.bola(10);
        for (int i = 0; i < 70; ++i) sim.cuadro(10);
        sim.pausa = true;
        for (int i = 0; i < 420; ++i) sim.cuadro(0);
        sim.pausa = false;
        sim.cuadro(10);
        comprobar(sim.registrado == 0, "Nulo con pausa del primer tiro",
                  "registra " + std::to_string(sim.registrado) + " (esperado 0)");
    }

    // Strike real con pinos que tardan 1.5 s en caer: sigue siendo strike.
    {
        Simulador sim;
        sim.quieto(10, 60);
        sim.bola(10);
        for (int i = 0; i < 45; ++i) sim.cuadro(10);
        for (int i = 0; i < 150 && sim.registrado < 0; ++i) sim.cuadro(0, false, false, 0, 2000);
        comprobar(sim.registrado == 10, "Strike real, caida 1.5 s despues de la bola",
                  "registra " + std::to_string(sim.registrado) + " (esperado 10)");
    }
}

void pruebasDeckSinBola() {
    std::printf("\n== Nulo con bola oscura: el deck sube los pinos (version-5) ==\n");

    // La IA no ve la bola negra. La maquina sube los 10 pinos derechos y
    // juntos: es un tiro nulo (0), no un strike.
    {
        Simulador sim;
        sim.quieto(10, 60);
        sim.levantados = 10;
        for (int i = 0; i < 150 && sim.registrado < 0; ++i) sim.cuadro(0, false, false, 0, 2000);
        comprobar(sim.registrado == 0, "Sin bola: el deck sube los 10 pinos",
                  "registra " + std::to_string(sim.registrado) + " (esperado 0, antes 10)");
    }

    // Caen 3 sin bola y el deck se lleva los 7 que quedaban: cuentan 3.
    {
        Simulador sim;
        sim.quieto(10, 60);
        sim.levantados = 7;
        for (int i = 0; i < 150 && sim.registrado < 0; ++i) sim.cuadro(0, false, false, 0, 2000);
        comprobar(sim.registrado == 3, "Sin bola: caen 3 y el deck sube 7",
                  "registra " + std::to_string(sim.registrado) + " (esperado 3)");
    }

    // Strike real sin bola vista (los pinos no suben): sigue siendo 10.
    {
        Simulador sim;
        sim.quieto(10, 60);
        sim.levantados = 0;
        for (int i = 0; i < 150 && sim.registrado < 0; ++i) sim.cuadro(0, false, false, 0, 2000);
        comprobar(sim.registrado == 10, "Sin bola: strike real (nada sube)",
                  "registra " + std::to_string(sim.registrado) + " (esperado 10)");
    }

    // Con la bola vista manda la regla de la ventana (4.13b): un strike real
    // no se toca aunque el validador marque pinos subiendo.
    {
        Simulador sim;
        sim.quieto(10, 60);
        sim.bola(10);
        sim.levantados = 10;
        for (int i = 0; i < 10; ++i) sim.cuadro(10);
        for (int i = 0; i < 150 && sim.registrado < 0; ++i) sim.cuadro(0, false, false, 0, 2000);
        comprobar(sim.registrado == 10, "Con bola: strike real no cambia",
                  "registra " + std::to_string(sim.registrado) + " (esperado 10)");
    }
}

// Cajas de la vista real (captura 05/12): pino 1 delante, pino 5 detras.
const cv::Rect PINO1(1130, 490, 115, 310);
const cv::Rect PINO5(1140, 420, 55, 220);
const cv::Rect PINO4(900, 400, 55, 210);

void pruebasPinoTapado() {
    std::printf("\n== Pino tapado y deck en el validador (version-5) ==\n");

    comprobar(pinoDetrasDe(PINO5, PINO1), "Geometria: el 5 queda detras del 1", "");
    comprobar(!pinoDetrasDe(PINO4, PINO1), "Geometria: el 4 no esta detras del 1", "");
    comprobar(!pinoDetrasDe(PINO1, PINO5), "Geometria: el 1 no esta detras del 5", "");

    // 3a: el 5 deja de verse mientras el 1 sigue en pie -> sigue contando.
    {
        ValidadorPinos v;
        int64_t t = 1000;
        for (int i = 0; i < 30; ++i) v.actualizar({PINO1, PINO5, PINO4}, t += 33);
        for (int i = 0; i < 90; ++i) v.actualizar({PINO1, PINO4}, t += 33);
        const int conUno = v.enPieRecientes(t, MS_CAIDA);
        comprobar(conUno == 3, "El 5 tapado 3 s con el 1 en pie",
                  "en pie " + std::to_string(conUno) + " (esperado 3)");
        for (int i = 0; i < 60; ++i) v.actualizar({PINO4}, t += 33);
        const int sinUno = v.enPieRecientes(t, MS_CAIDA);
        comprobar(sinUno == 1, "Cae el 1: el 5 tambien se suelta",
                  "en pie " + std::to_string(sinUno) + " (esperado 1)");
    }

    // Deck: los pinos suben derechos y desaparecen juntos.
    {
        ValidadorPinos v;
        int64_t t = 1000;
        for (int i = 0; i < 30; ++i) v.actualizar({PINO1, PINO5, PINO4}, t += 33);
        for (int k = 1; k <= 6; ++k) {
            const cv::Point arriba(0, -6 * k);
            v.actualizar({PINO1 + arriba, PINO5 + arriba, PINO4 + arriba}, t += 33);
        }
        for (int i = 0; i < 15; ++i) v.actualizar({}, t += 33);
        const int lev = v.levantadosPorMaquina(t);
        comprobar(lev == 3, "Deck: 3 pinos suben y desaparecen",
                  "levantados " + std::to_string(lev) + " (esperado 3)");
    }

    // Caida normal: desaparecen sin subir -> no es la maquina.
    {
        ValidadorPinos v;
        int64_t t = 1000;
        for (int i = 0; i < 30; ++i) v.actualizar({PINO1, PINO5, PINO4}, t += 33);
        for (int k = 1; k <= 5; ++k) {
            // se inclinan: la caja se ensancha y baja
            const cv::Rect a(PINO1.x - 10 * k, PINO1.y + 8 * k, PINO1.width + 25 * k, PINO1.height - 8 * k);
            const cv::Rect b(PINO4.x - 8 * k, PINO4.y + 6 * k, PINO4.width + 15 * k, PINO4.height - 6 * k);
            v.actualizar({a, b}, t += 33);
        }
        for (int i = 0; i < 15; ++i) v.actualizar({}, t += 33);
        const int lev = v.levantadosPorMaquina(t);
        comprobar(lev == 0, "Caida real: los pinos no suben",
                  "levantados " + std::to_string(lev) + " (esperado 0)");
    }

    // Temblor normal de la caja (+-3 px): no cuenta como subida.
    {
        ValidadorPinos v;
        int64_t t = 1000;
        for (int i = 0; i < 60; ++i) {
            const cv::Point temblor(0, (i % 3) - 1 * 3);
            v.actualizar({PINO1 + temblor, PINO4 + temblor}, t += 33);
        }
        for (int i = 0; i < 15; ++i) v.actualizar({}, t += 33);
        const int lev = v.levantadosPorMaquina(t);
        comprobar(lev == 0, "Temblor de la caja y desaparecen",
                  "levantados " + std::to_string(lev) + " (esperado 0)");
    }
}

void pruebasBarraSobreexpuesta() {
    std::printf("\n== Barra blanca sobreexpuesta y luz azul (version-5) ==\n");

    // Detector: pista oscura, luego la barra blanca tapa casi todo el cuadro.
    {
        DetectorBarra d;
        cv::Rect caja;
        const cv::Mat oscuro(360, 640, CV_8UC1, cv::Scalar(40));
        cv::Mat blanco = oscuro.clone();
        blanco(cv::Rect(0, 0, 640, 300)).setTo(255);
        for (int i = 0; i < 5; ++i) d.actualizar(oscuro, caja);
        const bool primero = d.actualizar(blanco, caja);
        const bool segundo = d.actualizar(blanco, caja);
        comprobar(!primero && segundo && d.diagnostico().sobreexpuesta,
                  "Barra blanca: se detecta al 2.o cuadro",
                  std::string("cuadro1=") + (primero ? "si" : "no") +
                      " cuadro2=" + (segundo ? "si" : "no"));
        // Destello de un solo cuadro: no es barra.
        DetectorBarra d2;
        for (int i = 0; i < 5; ++i) d2.actualizar(oscuro, caja);
        const bool f1 = d2.actualizar(blanco, caja);
        const bool f2 = d2.actualizar(oscuro, caja);
        comprobar(!f1 && !f2, "Destello de un cuadro: no es barra", "");
        // Pinos blancos en pie (zona chica): no es barra.
        DetectorBarra d3;
        cv::Mat pinos = oscuro.clone();
        for (int k = 0; k < 10; ++k) pinos(cv::Rect(100 + 45 * k, 150, 20, 120)).setTo(255);
        bool alguno = false;
        for (int i = 0; i < 10; ++i) alguno = d3.actualizar(pinos, caja) || alguno;
        comprobar(!alguno, "Pinos blancos en pie: no es barra", "");
    }

    // Seguimiento: nulo sin bola en el primer tiro. La barra (ahora vista)
    // baja, abre la pausa de 14 s y tapa los pinos: el tiro es 0, no strike.
    {
        Simulador sim;
        sim.quieto(10, 150);
        sim.pausa = true;
        for (int i = 0; i < 60; ++i) sim.cuadro(10, false, true, -1, -1);
        for (int i = 0; i < 300; ++i) sim.cuadro(10, false, false, -1, -1);
        sim.pausa = false;
        for (int i = 0; i < 120 && sim.registrado < 0; ++i) sim.cuadro(10);
        comprobar(sim.registrado == 0, "Nulo sin bola: barra blanca y pausa",
                  "registra " + std::to_string(sim.registrado) + " (esperado 0)");
    }

    // Luz azul: a la IA le llega el canal verde en gris. Pino cian brillante,
    // fondo azul/morado oscuro en verde.
    {
        cv::Mat cuadro(360, 640, CV_8UC3, cv::Scalar(150, 10, 60));      // BGR morado-azul
        cuadro(cv::Rect(300, 100, 40, 150)).setTo(cv::Scalar(240, 220, 90)); // pino cian
        bool luzAzul = false;
        const cv::Mat ia = prepararParaIA(cuadro, luzAzul, true);
        const cv::Vec3b pino = ia.at<cv::Vec3b>(175, 320);
        const cv::Vec3b fondo = ia.at<cv::Vec3b>(30, 30);
        const bool gris = pino[0] == pino[1] && pino[1] == pino[2];
        comprobar(luzAzul && gris && pino[1] > fondo[1] + 100,
                  "Luz azul: canal verde, pino claro sobre fondo oscuro",
                  "pino=" + std::to_string(pino[1]) + " fondo=" + std::to_string(fondo[1]));
    }
}

void pruebasCaidaPegadaBarra() {
    std::printf("\n== La barra manda en los nulos (version-5) ==\n");

    // Sin bola: los pinos dejan de verse y 0.3 s despues se detecta la barra
    // blanca (la tapo antes de confirmarse). Antes: barrido sin tiro (no se
    // registraba nada y el turno no avanzaba). Ahora: 0.
    for (int conPausa = 0; conPausa <= 1; ++conPausa) {
        Simulador sim;
        sim.quieto(10, 150);
        for (int i = 0; i < 9; ++i) sim.cuadro(0, false, false, 0, 450 + 33 * i);
        sim.pausa = conPausa == 1;
        for (int i = 0; i < 60; ++i) sim.cuadro(0, false, true, 0, 800);
        for (int i = 0; i < 300; ++i) sim.cuadro(conPausa ? 10 : 0, false, false, conPausa ? 10 : 0, 2000);
        sim.pausa = false;
        for (int i = 0; i < 120 && sim.registrado < 0; ++i) sim.cuadro(10);
        comprobar(sim.registrado == 0,
                  std::string("Nulo sin bola: pinos tapados 0.3 s antes de la barra") +
                      (conPausa ? " (con pausa)" : ""),
                  "registra " + std::to_string(sim.registrado) + " (esperado 0, antes no registraba)");
    }

    // Bola fantasma: una deteccion de "bola" y 1.5 s despues la barra tapa
    // los pinos (dentro de la ventana de 2.5 s). Antes: strike. Ahora: 0.
    {
        Simulador sim;
        sim.quieto(10, 150);
        sim.bola(10);
        for (int i = 0; i < 45; ++i) sim.cuadro(10);
        for (int i = 0; i < 9; ++i) sim.cuadro(0, false, false, 0, 450 + 33 * i);
        for (int i = 0; i < 60 && sim.registrado < 0; ++i) sim.cuadro(0, false, true, 0, 800);
        for (int i = 0; i < 120 && sim.registrado < 0; ++i) sim.cuadro(0, false, false, 0, 2000);
        comprobar(sim.registrado == 0, "Bola fantasma + barra tapa los pinos",
                  "registra " + std::to_string(sim.registrado) + " (esperado 0, antes 10)");
    }

    // Strike real con bola: caen al momento, la barra llega 3 s despues.
    {
        Simulador sim;
        sim.quieto(10, 150);
        sim.bola(10);
        for (int i = 0; i < 90 && sim.registrado < 0; ++i) sim.cuadro(0, false, false, 0, 450 + 33 * i);
        for (int i = 0; i < 60; ++i) sim.cuadro(0, false, true, 0, 4000);
        comprobar(sim.registrado == 10, "Strike real con bola, barra 3 s despues",
                  "registra " + std::to_string(sim.registrado) + " (esperado 10)");
    }

    // Strike real SIN bola vista: la barra llega 2 s despues de la caida.
    {
        Simulador sim;
        sim.quieto(10, 150);
        for (int i = 0; i < 60 && sim.registrado < 0; ++i) sim.cuadro(0, false, false, 0, 450 + 33 * i);
        for (int i = 0; i < 60; ++i) sim.cuadro(0, false, true, 0, 4000);
        comprobar(sim.registrado == 10, "Strike real sin bola, barra 2 s despues",
                  "registra " + std::to_string(sim.registrado) + " (esperado 10)");
    }

    // Caen 4 sin bola (quedan 6) y la barra baja 2 s despues: cuentan 4.
    {
        Simulador sim;
        sim.quieto(10, 150);
        for (int i = 0; i < 60 && sim.registrado < 0; ++i) sim.cuadro(6);
        for (int i = 0; i < 60; ++i) sim.cuadro(0, false, true, 0, 800);
        comprobar(sim.registrado == 4, "Caen 4 sin bola, barra 2 s despues",
                  "registra " + std::to_string(sim.registrado) + " (esperado 4)");
    }
}

void pruebasTurnoYAviso() {
    std::printf("\n== Turno al registrar y aviso ESPERE / TU TURNO ==\n");
    std::string m;

    // Frame completo por vision: el turno pasa al registrar (sin barra).
    {
        BowlingGame g({"Eduardo", "Sait"});
        CachePrimerTiro cache;
        registrarConCache(g, cache, 0, false, m);
        const bool mismo = g.indiceJugadorActual() == 0 && g.jugadorActual().numeroTiro() == 2;
        registrarConCache(g, cache, 8, false, m);
        comprobar(mismo && g.indiceJugadorActual() == 1 && !g.cambioTurnoPendiente(),
                  "Turno pasa al registrar el 2.o tiro (sin barra)",
                  "turno de " + g.jugadorActual().nombre + " (esperado Sait)");
    }

    // Secuencia del aviso: pausa -> ESPERE grande con cuenta; fin de pausa y
    // pinos quietos 1 s -> TU TURNO grande 3 s, luego pequeno; bola -> TIRO.
    {
        CalculadorAviso c;
        int64_t t = 0;
        AvisoPista a;
        a = c.actualizar(t, false, "Sait", true, 9000, false, false, -1);
        const bool espere = a.estado == AvisoPista::ESPERE && a.grande &&
                            a.texto.find("(9 s)") != std::string::npos;
        t += 9000;
        a = c.actualizar(t, false, "Sait", false, 0, false, false, 10);
        const bool sigueEspere = a.estado == AvisoPista::ESPERE;   // pinos aun no quietos
        for (int i = 0; i < 70; ++i) { t += 33; a = c.actualizar(t, false, "Sait", false, 0, false, false, 10); }
        const bool turno = a.estado == AvisoPista::TU_TURNO && a.grande &&
                           a.texto == "TU TURNO: SAIT";
        for (int i = 0; i < 100; ++i) { t += 33; a = c.actualizar(t, false, "Sait", false, 0, false, false, 10); }
        const bool pequeno = a.estado == AvisoPista::TU_TURNO && !a.grande;
        // Barra suelta un cuadro: no parpadea a ESPERE.
        t += 33; a = c.actualizar(t, false, "Sait", false, 0, true, false, 10);
        const bool sinParpadeo = a.estado == AvisoPista::TU_TURNO;
        t += 33; a = c.actualizar(t, false, "Sait", false, 0, false, true, 10);
        const bool tiro = a.estado == AvisoPista::TIRO_EN_CURSO;
        comprobar(espere && sigueEspere && turno && pequeno && sinParpadeo && tiro,
                  "Secuencia ESPERE -> TU TURNO -> TIRO",
                  std::string("espere=") + (espere ? "ok" : "X") + " quieto=" +
                      (sigueEspere ? "ok" : "X") + " turno=" + (turno ? "ok" : "X") +
                      " pequeno=" + (pequeno ? "ok" : "X") + " parpadeo=" +
                      (sinParpadeo ? "ok" : "X") + " tiro=" + (tiro ? "ok" : "X"));
    }
}

void pruebasCanaleta() {
    std::printf("\n== Canaleta (0 pinos) con bola no vista o barra intermitente ==\n");

    // 1.er tiro, la IA no ve la bola: la barra hace su ciclo sin caida -> 0.
    {
        Simulador sim;
        sim.quieto(10, 150);                      // escena lista (> 3 s)
        for (int i = 0; i < 60; ++i) sim.cuadro(10, false, true);
        comprobar(sim.registrado == 0 && sim.s.registroSinBola(),
                  "Canaleta sin bola vista (1.er tiro)",
                  "registrado=" + std::to_string(sim.registrado));
    }
    // Bola vista en 1 solo cuadro (no arma el tiro): igual es 0.
    {
        Simulador sim;
        sim.quieto(10, 150);
        sim.cuadro(10, true);
        sim.quieto(10, 60);
        for (int i = 0; i < 60; ++i) sim.cuadro(10, false, true);
        comprobar(sim.registrado == 0, "Canaleta con bola en 1 cuadro",
                  "registrado=" + std::to_string(sim.registrado));
    }
    // 2.o tiro con 3 en pie, bola vista, barra intermitente (1 cuadro cada
    // 0.66 s) y los pinos a la vista: cierra con una deteccion -> 0.
    {
        Simulador sim;
        sim.maxEnPie = 3;
        sim.pieCache = 3;
        sim.quieto(3, 60);
        sim.bola(3);
        sim.quieto(3, 90);
        for (int i = 0; i < 200 && sim.registrado < 0; ++i) sim.cuadro(3, false, i % 20 == 0);
        comprobar(sim.registrado == 0, "Canaleta en 2.o tiro con barra intermitente",
                  "registrado=" + std::to_string(sim.registrado));
    }
    // 2.o tiro sin bola vista: la barra barre los 3 que quedaban. Es 0, no 3.
    {
        Simulador sim;
        sim.maxEnPie = 3;
        sim.pieCache = 3;
        sim.quieto(3, 150);
        int primero = -1, despues = -1;
        for (int i = 0; i < 300; ++i) {
            const int v = (i < 30) ? 3 : 0;
            const int r = sim.cuadro(v, false, i < 60, -1, v > 0 ? 0 : 2000);
            if (r >= 0) {
                if (primero < 0) primero = r;
                else despues = r;
                sim.pausa = true;                 // la app abre la pausa de acomodo
            }
        }
        comprobar(primero == 0 && despues < 0, "Barrido del 2.o tiro sin bola: 0 (no 3)",
                  "registro=" + std::to_string(primero) + " extra=" + std::to_string(despues));
    }
    // Falsos positivos de barra: no registran.
    {
        Simulador a;
        a.quieto(10, 150);
        a.cuadro(10, false, true);                // 1 cuadro suelto
        a.cuadro(10, false, true);                // 2 cuadros
        a.quieto(10, 100);
        Simulador b;                              // barra justo al arrancar
        for (int i = 0; i < 60; ++i) b.cuadro(10, false, true);
        b.quieto(10, 100);
        Simulador c;                              // barra 1 s tras la pausa
        c.pausa = true;
        c.quieto(10, 30);
        c.pausa = false;
        c.quieto(10, 30);
        for (int i = 0; i < 60; ++i) c.cuadro(10, false, true);
        comprobar(a.registrado < 0 && b.registrado < 0 && c.registrado < 0,
                  "Barra sin ciclo completo o escena no lista: no registra",
                  "suelta=" + std::to_string(a.registrado) + " arranque=" +
                      std::to_string(b.registrado) + " trasPausa=" +
                      std::to_string(c.registrado));
    }
}

void pruebasAcomodo() {
    std::printf("\n== Verificacion tras el acomodo ==\n");

    // Primer tiro registrado como 9 (quedaba 1), tras el acomodo hay 4.
    {
        BowlingGame g({"A", "B"});
        CachePrimerTiro cache;
        std::string m;
        registrarConCache(g, cache, 9, false, m);
        VerificadorAcomodo v;
        int64_t t = 0;
        v.iniciar(t, cache.pieParaTiroActual(g));
        int vistos = -1;
        for (int i = 0; i < 100 && vistos < 0; ++i) {
            t += 33;
            vistos = v.actualizar(4, false, false, false, t);
        }
        bool ok = false;
        if (vistos > v.esperados()) ok = g.corregirPrimerTiro(10 - vistos, m);
        comprobar(ok && g.jugadores()[0].frames[0][0] == 6 && g.pinosEnPieEsperados() == 4,
                  "Registro 9, tras el acomodo se ven 4",
                  "primer tiro=" + std::to_string(g.jugadores()[0].frames[0][0]) +
                      " esperados=" + std::to_string(g.pinosEnPieEsperados()) + " (esperado 6 y 4)");
    }

    // Se ven MENOS de los esperados: no se corrige hacia arriba.
    {
        std::string m;
        BowlingGame h({"A"});
        registrarPuntos(h, 6, m);
        const bool ok = h.corregirPrimerTiro(8, m);
        comprobar(!ok && h.jugadores()[0].frames[0][0] == 6, "No corrige hacia arriba",
                  "primer tiro=" + std::to_string(h.jugadores()[0].frames[0][0]) + " | " + m);
    }

    // La bola aparece antes de que el conteo se estabilice: no se decide.
    {
        VerificadorAcomodo v;
        v.iniciar(0, 1);
        int r = -1;
        int64_t t = 0;
        for (int i = 0; i < 20; ++i) { t += 33; r = v.actualizar(4, false, false, false, t); }
        t += 33;
        r = v.actualizar(4, true, false, false, t);
        for (int i = 0; i < 100 && r < 0; ++i) { t += 33; r = v.actualizar(4, false, false, false, t); }
        comprobar(r < 0 && !v.activo(), "Bola antes del conteo estable: no corrige",
                  "resultado=" + std::to_string(r));
    }
}

std::string tirosDe(const Jugador& j) {
    std::string s;
    for (const auto& f : j.frames) {
        s += "[";
        for (size_t i = 0; i < f.size(); ++i) s += (i ? "," : "") + std::to_string(f[i]);
        s += "]";
    }
    return s;
}

void pruebasCorreccion() {
    std::printf("\n== Tecla C: corregir el ultimo tiro ==\n");
    std::string m;

    // Strike falso ya confirmado (el turno paso a B): 10 -> 9 devuelve el
    // turno a A para su segundo tiro.
    {
        BowlingGame g({"A", "B"});
        registrarPuntos(g, 10, m);
        g.confirmarCambioTurno();
        const bool ok = g.corregirUltimoTiro(9, m);
        comprobar(ok && g.indiceJugadorActual() == 0 && g.jugadorActual().numeroTiro() == 2 &&
                      g.pinosEnPieEsperados() == 1,
                  "Strike falso confirmado 10 -> 9",
                  "turno de " + g.jugadorActual().nombre + ", tiro " +
                      std::to_string(g.jugadorActual().numeroTiro()) + " | " + m);
    }

    // Strike falso con el cambio aun pendiente (sin barra): al confirmar, el
    // turno se queda con A.
    {
        BowlingGame g({"A", "B"});
        registrarPuntos(g, 10, m);
        g.corregirUltimoTiro(9, m);
        g.confirmarCambioTurno();
        comprobar(g.indiceJugadorActual() == 0 && g.jugadorActual().numeroTiro() == 2,
                  "Strike falso con cambio pendiente 10 -> 9",
                  "turno de " + g.jugadorActual().nombre);
    }

    // 7 -> 10: el frame queda completo y el turno pasa a B.
    {
        BowlingGame g({"A", "B"});
        registrarPuntos(g, 7, m);
        g.confirmarCambioTurno();
        const bool ok = g.corregirUltimoTiro(10, m);
        comprobar(ok && g.indiceJugadorActual() == 1 && tirosDe(g.jugadores()[0]).substr(0, 6) == "[10][]",
                  "Primer tiro 7 -> 10 (strike)",
                  "turno de " + g.jugadorActual().nombre + " frames A=" +
                      tirosDe(g.jugadores()[0]).substr(0, 6));
    }

    // Correccion invalida: [7,2] y el 2 pasa a 5 (7+5 > 10).
    {
        BowlingGame g({"A", "B"});
        registrarTiro(g, 7, m);
        registrarTiro(g, 2, m);
        const bool ok = g.corregirUltimoTiro(5, m);
        comprobar(!ok && tirosDe(g.jugadores()[0]).substr(0, 5) == "[7,2]",
                  "Correccion invalida 7+5", m);
    }

    // Spare en el 10.o frame corregido a abierto: ya no hay tercer tiro.
    {
        BowlingGame g({"P"});
        for (int i = 0; i < 18; ++i) registrarTiro(g, 0, m);
        registrarTiro(g, 5, m);
        registrarTiro(g, 5, m);
        const bool ok = g.corregirUltimoTiro(4, m);
        comprobar(ok && g.juegoTerminado() && g.jugadores()[0].total() == 9,
                  "10.o frame: spare 5/5 -> 5 4 (termina)",
                  "terminado=" + std::string(g.juegoTerminado() ? "si" : "no") + " total=" +
                      std::to_string(g.jugadores()[0].total()));
    }
}

// ------------------------------------------------------------------
// Marcador
// ------------------------------------------------------------------

int partida(const std::vector<int>& tiros) {
    BowlingGame g({"P"});
    std::string m;
    for (int t : tiros) registrarTiro(g, t, m);
    return g.jugadores()[0].total();
}

void pruebasMarcador() {
    std::printf("\n== Marcador (reglas) ==\n");

    int t = partida(std::vector<int>(12, 10));
    comprobar(t == 300, "Partida perfecta", "total " + std::to_string(t) + " (esperado 300)");

    t = partida({9, 1, 9, 1, 9, 1, 9, 1, 9, 1, 9, 1, 9, 1, 9, 1, 9, 1, 9, 1, 9});
    comprobar(t == 190, "9 / en los 10 frames + 9", "total " + std::to_string(t) + " (esperado 190)");

    t = partida(std::vector<int>(20, 0));
    comprobar(t == 0, "Todo canaleta", "total " + std::to_string(t) + " (esperado 0)");

    t = partida({10, 9, 1, 10, 6, 3});
    comprobar(t == 68, "Regresion 1848: X, 9/, X, 6 3",
              "total " + std::to_string(t) + " (esperado 68)");

    // Conteo imposible desde la vision: 7 y luego "5" (solo quedaban 3).
    // Antes se ajustaba a 3 y se registraba un spare.
    {
        BowlingGame g({"A", "B"});
        std::string m;
        registrarPuntos(g, 7, m);
        g.confirmarCambioTurno();
        const bool ok = registrarPuntos(g, 5, m);
        const std::string tiros = tirosDe(g.jugadores()[0]).substr(0, 5);
        comprobar(!ok && tiros == "[7][]", "Vision: 7 y luego 5 (imposible)",
                  "aceptado=" + std::string(ok ? "si" : "no") + " frames=" + tiros +
                      " | " + m);
        // El operador ingresa el valor correcto a mano.
        registrarTiro(g, 2, m);
        comprobar(tirosDe(g.jugadores()[0]).substr(0, 7) == "[7,2][]" &&
                      g.indiceJugadorActual() == 1,
                  "Correccion manual tras el descarte", "frames=" +
                      tirosDe(g.jugadores()[0]).substr(0, 7) + " turno de " +
                      g.jugadorActual().nombre);
    }

    // Tecla imposible: se rechaza en vez de ajustarla.
    {
        BowlingGame g({"A"});
        std::string m;
        registrarTiro(g, 6, m);
        const bool ok = registrarTiro(g, 6, m);
        comprobar(!ok && tirosDe(g.jugadores()[0]).substr(0, 5) == "[6][]",
                  "Teclado: 6 y luego 6 (imposible)",
                  "aceptado=" + std::string(ok ? "si" : "no") + " | " + m);
    }
}

} // namespace

int main() {
    pruebasSeguimiento();
    pruebasCasosLimite();
    pruebasSinBola();
    pruebasTiroNulo();
    pruebasDeckSinBola();
    pruebasPinoTapado();
    pruebasBarraSobreexpuesta();
    pruebasCaidaPegadaBarra();
    pruebasTurnoYAviso();
    pruebasCanaleta();
    pruebasAcomodo();
    pruebasCorreccion();
    pruebasMarcador();
    std::printf("\n%s: %d fallo(s)\n", fallos == 0 ? "TODO OK" : "HAY FALLOS", fallos);
    return fallos == 0 ? 0 : 1;
}
