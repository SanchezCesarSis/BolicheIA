// Pruebas de reglas y conteo de pinos, sin camara ni modelo.
//
// Simulan cuadros de 33 ms para SeguimientoTiros y partidas completas para
// el marcador. No sustituyen la validacion con videos reales (README §8):
// comprueban que la logica cuenta lo que se le da y que el marcador no
// fabrica puntos.
//
// Uso: test_reglas.exe  -> imprime cada caso y devuelve 0 si todo pasa.

#include "configuracion.h"
#include "interfaz/aviso_pista.h"
#include "interfaz/clave_correccion.h"
#include "interfaz/tablero.h"
#include "vision/mapa_pinos.h"
#include "marcador.h"
#include "vision/seguimiento_tiros.h"
#include "vision/verificador_acomodo.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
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

    int cuadro(int vistos, bool bola = false, bool barra = false, int rack = -1,
               int64_t msUltimoPino = 0) {
        t += 33;
        const int r = s.actualizar(vistos, bola, barra, t, rack >= 0 ? rack : vistos, vistos,
                                   msUltimoPino, maxEnPie, pausa, pieCache);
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

    // Bola negra: la IA nunca ve la bola y la maquina se lleva los 10 pinos.
    // Antes: strike falso (10). Ahora: no se registra nada (el frame queda
    // abierto y la barra lo cierra en 0, ver el caso siguiente).
    {
        Simulador sim;
        sim.quieto(10, 60);
        for (int i = 0; i < 150; ++i) sim.cuadro(0);   // sin bola, la maquina se los lleva
        comprobar(sim.registrado < 0, "Sin bola: la maquina levanta los 10",
                  "registro=" + std::to_string(sim.registrado) +
                  " (esperado ninguno, antes 10)");
    }

    // El mismo caso, pero completo: la maquina vuelve a montar 10 y baja la
    // barra. La rama de canaleta cierra el tiro en 0 (no en 10).
    {
        Simulador sim;
        sim.quieto(10, 60);
        for (int i = 0; i < 60; ++i) sim.cuadro(0);    // la maquina se lleva los 10
        sim.quieto(10, 90);                           // vuelve a montar el rack
        for (int i = 0; i < 15 && sim.registrado < 0; ++i) sim.cuadro(10, false, true);
        comprobar(sim.registrado == 0, "Sin bola: maquina remonta 10 y barra cierra en 0",
                  "registra " + std::to_string(sim.registrado) + " (esperado 0, antes 10)");
    }

    // La barra manda (8/12): la barra se detecta con los 10 todavia
    // levantados (conteo 0). Antes volvia a contar strike.
    {
        Simulador sim;
        sim.quieto(10, 60);
        for (int i = 0; i < 30; ++i) sim.cuadro(0);    // la maquina los levanta
        for (int i = 0; i < 15 && sim.registrado < 0; ++i) sim.cuadro(0, false, true);
        comprobar(sim.registrado == 0, "Sin bola: barra con los 10 levantados",
                  "registra " + std::to_string(sim.registrado) + " (esperado 0, antes 10)");
    }

    // La barra llega 0.5 s despues de remontar (antes no registraba nada y
    // el siguiente tiro se corria al 1.er tiro). Un solo cuadro de barra basta.
    {
        Simulador sim;
        sim.quieto(10, 60);
        for (int i = 0; i < 60; ++i) sim.cuadro(0);
        sim.quieto(10, 15);
        sim.cuadro(10, false, true);
        comprobar(sim.registrado == 0, "Sin bola: barra 0.5 s tras remontar, 1 cuadro",
                  "registra " + std::to_string(sim.registrado) + " (esperado 0, antes ninguno)");
        const bool cambio = sim.s.tomarCambioTurno();
        comprobar(cambio, "Sin bola: la barra confirma el cambio de tiro",
                  cambio ? "confirmado" : "sin confirmar");
    }

    // La barra no se detecta: a los 7 s se cierra en 0 igual (respaldo).
    {
        Simulador sim;
        sim.quieto(10, 60);
        for (int i = 0; i < 60; ++i) sim.cuadro(0);
        for (int i = 0; i < 300 && sim.registrado < 0; ++i) sim.cuadro(10);
        comprobar(sim.registrado == 0, "Sin bola y sin barra: respaldo en 0",
                  "registra " + std::to_string(sim.registrado) + " (esperado 0, antes ninguno)");
    }

    // Parpadeo: el conteo cae a 0 un instante y vuelve. No se congela nada.
    {
        Simulador sim;
        sim.quieto(10, 60);
        for (int i = 0; i < 5; ++i) sim.cuadro(0);
        sim.quieto(10, 300);
        comprobar(sim.registrado < 0, "Parpadeo a 0 sin bola: no registra",
                  "registro=" + std::to_string(sim.registrado) + " (esperado ninguno)");
    }

    // Tiro de 8 sin bola vista y la maquina levanta los 2 que quedan antes
    // de 1.5 s: el congelamiento guarda el 8 (antes daba 0).
    {
        Simulador sim;
        sim.quieto(10, 90);
        sim.quieto(2, 20);                             // 2 en pie 0.66 s
        for (int i = 0; i < 60; ++i) sim.cuadro(0);    // la maquina los levanta
        for (int i = 0; i < 15 && sim.registrado < 0; ++i) sim.cuadro(0, false, true);
        comprobar(sim.registrado == 8, "Sin bola: 8 y la maquina levanta rapido",
                  "registra " + std::to_string(sim.registrado) + " (esperado 8, antes 0)");
    }

    // Frame fantasma: se registra 8, la pausa termina sin ver la barra y la
    // barra aparece despues. Solo confirma el cambio, no agrega un 0.
    {
        Simulador sim;
        sim.quieto(10, 90);
        sim.bola(10);
        for (int i = 0; i < 90 && sim.registrado < 0; ++i) sim.cuadro(2);
        const int primero = sim.registrado;
        sim.registrado = -1;
        sim.maxEnPie = 2;
        sim.pausa = true;
        sim.quieto(2, 420);
        sim.pausa = false;
        sim.quieto(2, 120);
        bool confirmo = false;
        for (int i = 0; i < 10; ++i) {
            sim.cuadro(2, false, true);
            confirmo = confirmo || sim.s.tomarCambioTurno();
        }
        sim.quieto(2, 100);
        comprobar(primero == 8 && sim.registrado < 0 && confirmo,
                  "Barra tardia tras la pausa: no hay 0 fantasma",
                  "primero=" + std::to_string(primero) + " despues=" +
                      std::to_string(sim.registrado) + (confirmo ? " confirma" : " sin confirmar") +
                      " (esperado 8, ninguno, confirma)");
    }

    // Con bola vista, un strike real sigue valiendo 10.
    {
        Simulador sim;
        sim.quieto(10, 60);
        sim.bola(10);
        for (int i = 0; i < 90 && sim.registrado < 0; ++i) sim.cuadro(0);
        comprobar(sim.registrado == 10, "Con bola: strike real sigue en 10",
                  "registra " + std::to_string(sim.registrado) + " (esperado 10)");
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

    // Secuencia del aviso: pausa -> ESPERE en banda con cuenta; fin de pausa
    // y pinos quietos 1 s -> TU TURNO grande 2 s, luego banda; bola -> TIRO.
    {
        CalculadorAviso c;
        int64_t t = 0;
        AvisoPista a;
        a = c.actualizar(t, false, "Sait", true, 9000, false, false, -1);
        const bool espere = a.estado == AvisoPista::ESPERE && !a.grande &&   // banda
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

void pruebasPantalla() {
    std::printf("\n== Resultado grande, REVISANDO TIRO y confirmacion de R / ESC ==\n");
    std::string m;

    // Tipo del ultimo tiro: frames 1-9 y frame 10 (el rack se repone).
    {
        struct Caso { std::vector<int> tiros; TipoResultado tipo; int pinos; const char* nombre; };
        const std::vector<Caso> casos = {
            {{10}, TipoResultado::STRIKE, 10, "strike"},
            {{7, 3}, TipoResultado::SPARE, 3, "spare 7/3"},
            {{0, 10}, TipoResultado::SPARE, 10, "spare 0/10 (no es strike)"},
            {{8}, TipoResultado::PINOS, 8, "8 pinos"},
            {{6, 2}, TipoResultado::PINOS, 2, "abierto 6-2"},
            {{0}, TipoResultado::PINOS, 0, "0 pinos"},
        };
        for (const Caso& c : casos) {
            BowlingGame g({"Ana"});
            for (int v : c.tiros) g.agregarTiro(v, m);
            int p = -1;
            const TipoResultado t = tipoUltimoTiro(g, p);
            comprobar(t == c.tipo && p == c.pinos, std::string("Resultado: ") + c.nombre,
                      "pinos=" + std::to_string(p));
        }
        // Frame 10: X X X / X 5 5 (spare) / 5 5 X (strike) / X 4 3.
        struct Caso10 { std::vector<int> tiros; TipoResultado tipo; const char* nombre; };
        const std::vector<Caso10> casos10 = {
            {{10, 10, 10}, TipoResultado::STRIKE, "frame 10: X X X"},
            {{10, 5, 5}, TipoResultado::SPARE, "frame 10: X 5 /"},
            {{5, 5, 10}, TipoResultado::STRIKE, "frame 10: 5 / X"},
            {{10, 4, 3}, TipoResultado::PINOS, "frame 10: X 4 3"},
        };
        for (const Caso10& c : casos10) {
            BowlingGame g({"Ana"});
            for (int i = 0; i < 9; ++i) { g.agregarTiro(0, m); g.agregarTiro(0, m); }
            for (int v : c.tiros) g.agregarTiro(v, m);
            int p = -1;
            const TipoResultado t = tipoUltimoTiro(g, p);
            comprobar(t == c.tipo, c.nombre, "pinos=" + std::to_string(p));
        }
    }

    // Textos del resultado.
    {
        const AvisoPista x = avisoResultado(TipoResultado::STRIKE, 10);
        const AvisoPista s = avisoResultado(TipoResultado::SPARE, 3);
        const AvisoPista p8 = avisoResultado(TipoResultado::PINOS, 8);
        const AvisoPista p1 = avisoResultado(TipoResultado::PINOS, 1);
        comprobar(x.texto == "STRIKE!" && s.texto == "SPARE!" && p8.texto == "8 PINOS" &&
                      p1.texto == "1 PINO" && x.grande && p8.grande,
                  "Textos del resultado grande", x.texto + " / " + s.texto + " / " + p8.texto);
    }

    // Prioridades: confirmacion > resultado > REVISANDO (solo sobre ESPERE) > base.
    {
        AvisoPista espere;
        espere.estado = AvisoPista::ESPERE;
        espere.texto = "ESPERE";
        AvisoPista turno;
        turno.estado = AvisoPista::TU_TURNO;
        turno.texto = "TU TURNO: ANA";
        const AvisoPista res = avisoResultado(TipoResultado::STRIKE, 10);
        const bool a = componerAviso(espere, "", &res, false).estado == AvisoPista::STRIKE;
        const bool b = componerAviso(espere, "", nullptr, true).estado == AvisoPista::REVISANDO;
        const bool c = componerAviso(turno, "", nullptr, true).estado == AvisoPista::TU_TURNO;
        const bool d = componerAviso(espere, "Presiona R", &res, true).estado ==
                       AvisoPista::CONFIRMAR;
        const bool e = componerAviso(espere, "", nullptr, false).estado == AvisoPista::ESPERE;
        comprobar(a && b && c && d && e, "Prioridad de avisos",
                  std::string("resultado>espere=") + (a ? "ok" : "X") +
                      " revisando=" + (b ? "ok" : "X") + " turno_visible=" + (c ? "ok" : "X") +
                      " confirmacion=" + (d ? "ok" : "X") + " base=" + (e ? "ok" : "X"));
    }

    // Confirmacion de R / ESC.
    {
        ConfirmacionTecla c;
        const bool primera = !c.pulsar('r', 0) && c.activa(100) &&
                             c.texto().find("reiniciar") != std::string::npos;
        const bool segunda = c.pulsar('R', 1500);          // r y R valen igual
        const bool tarde = !c.pulsar(27, 0) && !c.pulsar(27, 3500) && c.activa(3600);
        c.otraTecla();
        const bool cancelada = !c.activa(3700) && !c.pulsar(27, 3800);
        const bool mezcla = !c.pulsar('r', 3900);           // ESC y luego R: no confirma
        comprobar(primera && segunda && tarde && cancelada && mezcla,
                  "Confirmacion de R / ESC (doble pulsacion en 3 s)",
                  std::string("primera=") + (primera ? "ok" : "X") + " segunda=" +
                      (segunda ? "ok" : "X") + " tarde=" + (tarde ? "ok" : "X") +
                      " cancelada=" + (cancelada ? "ok" : "X") + " mezcla=" +
                      (mezcla ? "ok" : "X"));
    }
}

void pruebasTablero() {
    std::printf("\n== Tablero nuevo: puestos, reloj y diagrama de pinos ==\n");
    std::string m;

    // Puestos por total, con empate.
    {
        BowlingGame g({"A", "B", "C", "D"});
        const int tiros[][2] = {{5, 2}, {9, 0}, {5, 2}, {3, 1}};   // 7, 9, 7, 4
        for (auto& t : tiros) { g.agregarTiro(t[0], m); g.agregarTiro(t[1], m); }
        const std::vector<int> p = posicionesPorTotal(g);
        comprobar(p == std::vector<int>({2, 1, 2, 4}), "Puestos por total (empate comparte)",
                  std::to_string(p[0]) + " " + std::to_string(p[1]) + " " +
                      std::to_string(p[2]) + " " + std::to_string(p[3]));
    }

    // Reloj en espanol sin acentos.
    {
        std::tm t{};
        t.tm_hour = 9; t.tm_min = 5; t.tm_wday = 3; t.tm_mday = 17; t.tm_mon = 11;
        comprobar(textoHora(t) == "09:05" && textoFecha(t) == "Miercoles 17 dic",
                  "Hora y fecha del encabezado", textoHora(t) + " / " + textoFecha(t));
    }

    // Rack visto desde el foso: fila de atras abajo en la imagen y el 7 a la
    // derecha (espejo). Se aprende con los 10 quietos 1.5 s y luego se ubica
    // cada pino por cercania.
    {
        std::vector<cv::Rect> rack;
        const int tam[4] = {4, 3, 2, 1};
        const int yBase[4] = {600, 520, 460, 410};
        // x crece hacia la derecha; con espejo el pino de mas a la derecha de
        // cada fila es el de numero menor (7, 4, 2).
        for (int f = 0; f < 4; ++f)
            for (int k = 0; k < tam[f]; ++k) {
                const int x = 640 + (int)((k - (tam[f] - 1) / 2.0) * 120);
                rack.push_back(cv::Rect(x - 25, yBase[f] - 100, 50, 100));
            }
        MapaPinos mapa(true, false);
        mapa.actualizar(rack, 1000, false);
        const bool noAntes = !mapa.listo();
        mapa.actualizar(rack, 2600, false);
        const auto pos = mapa.posiciones();
        const bool siete = pos[6].x > pos[9].x && pos[6].y > pos[0].y;   // 7 a la derecha, abajo
        // Quedan 7, 10 y 5.
        std::vector<cv::Rect> quedan;
        for (int p : {7, 10, 5})
            quedan.push_back(cv::Rect((int)pos[p - 1].x - 22, (int)pos[p - 1].y - 95, 46, 96));
        mapa.actualizar(quedan, 3000, false);
        const auto e = mapa.estado();
        int enPie = 0;
        for (int v : e) enPie += (v == 1);
        const bool ok = e[6] == 1 && e[9] == 1 && e[4] == 1 && enPie == 3;
        // Durante la pausa el diagrama no cambia.
        mapa.actualizar({}, 3500, true);
        const bool pausa = mapa.estado()[6] == 1;
        comprobar(noAntes && mapa.listo() && siete && ok && pausa,
                  "Diagrama: aprende el rack y ubica 7, 10 y 5",
                  std::string("aprende=") + (mapa.listo() ? "si" : "no") + " espejo=" +
                      (siete ? "ok" : "X") + " enPie=" + std::to_string(enPie) +
                      " pausa=" + (pausa ? "ok" : "X"));
    }

    // Rack visto de frente (como el jugador, configuracion por defecto): fila
    // de atras ARRIBA en la imagen y el 7 a la izquierda.
    {
        std::vector<cv::Rect> rack;
        const int tam[4] = {4, 3, 2, 1};
        const int yBase[4] = {300, 360, 420, 490};   // 7-10 arriba, el 1 abajo
        for (int f = 0; f < 4; ++f)
            for (int k = 0; k < tam[f]; ++k) {
                const int x = 640 + (int)((k - (tam[f] - 1) / 2.0) * 120);
                rack.push_back(cv::Rect(x - 25, yBase[f] - 100, 50, 100));
            }
        MapaPinos mapa(MAPA_PINOS_ESPEJO, MAPA_PINOS_ATRAS_ARRIBA);
        mapa.actualizar(rack, 1000, false);
        mapa.actualizar(rack, 2600, false);
        const auto pos = mapa.posiciones();
        // 7 arriba a la izquierda, 10 arriba a la derecha, 1 abajo al centro.
        const bool orden = pos[6].x < pos[9].x && pos[6].y < pos[0].y &&
                           pos[0].y > pos[1].y && pos[1].x < pos[2].x;
        std::vector<cv::Rect> quedan;
        for (int p : {7, 10})
            quedan.push_back(cv::Rect((int)pos[p - 1].x - 22, (int)pos[p - 1].y - 95, 46, 96));
        mapa.actualizar(quedan, 3000, false);
        const auto e = mapa.estado();
        int enPie = 0;
        for (int v : e) enPie += (v == 1);
        const bool ok = e[6] == 1 && e[9] == 1 && enPie == 2;
        comprobar(mapa.listo() && orden && ok,
                  "Diagrama de frente: 7 arriba-izquierda, 1 abajo; split 7-10",
                  std::string("orden=") + (orden ? "ok" : "X") + " enPie=" + std::to_string(enPie));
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
        // 8/12: el 0 del 2.o tiro se apunta al ver el rack nuevo de la maquina.
        for (int i = 0; i < 90 && sim.registrado < 0; ++i) sim.cuadro(10);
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
            const int v = (i < 30) ? 3 : (i < 150 ? 0 : 10);   // 8/12: luego el rack nuevo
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
    // Frame fantasma (8/12): 2.o tiro con 2 en pie, la barra parpadea sin
    // bola y el rack NO cambia. Antes apuntaba 0 y cerraba el frame.
    {
        Simulador sim;
        sim.maxEnPie = 2;
        sim.pieCache = 2;
        sim.quieto(2, 150);
        for (int i = 0; i < 6; ++i) { sim.cuadro(2, false, true); sim.quieto(2, 3); }
        sim.quieto(2, 300);
        comprobar(sim.registrado < 0, "2.o tiro: barra sin bola y sin rack nuevo no apunta 0",
                  "registro=" + std::to_string(sim.registrado) + " (esperado ninguno, antes 0)");
    }
    // Lo mismo con una bola fantasma de 2 cuadros antes de la barra.
    {
        Simulador sim;
        sim.maxEnPie = 2;
        sim.pieCache = 2;
        sim.quieto(2, 150);
        sim.cuadro(2, true); sim.cuadro(2, true);
        sim.quieto(2, 60);
        sim.cuadro(2, false, true); sim.cuadro(2, false, true); sim.cuadro(2, false, true);
        sim.quieto(2, 300);
        comprobar(sim.registrado < 0, "2.o tiro: bola fantasma + barra sin rack nuevo no apunta 0",
                  "registro=" + std::to_string(sim.registrado) + " (esperado ninguno, antes 0)");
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

void pruebasRepetirTiro() {
    std::printf("\n== Tecla Z: repetir tiro ==\n");
    // 8 y luego un 0 fantasma cierra el frame y pasa a B. Z borra el 0 y
    // vuelve A en su 2.o tiro con 2 en pie.
    {
        BowlingGame g({"A", "B"});
        CachePrimerTiro cache;
        std::string m;
        registrarConCache(g, cache, 8, false, m);
        registrarConCache(g, cache, 0, false, m);
        const bool pasoAB = g.indiceJugadorActual() == 1;
        const bool ok = g.deshacerUltimoTiro(m);
        const Jugador& a = g.jugadores()[0];
        comprobar(pasoAB && ok && g.indiceJugadorActual() == 0 && a.numeroTiro() == 2 &&
                      a.pinosEnPieEsperados() == 2 && a.frames[0].size() == 1,
                  "Z borra el 0 fantasma y vuelve al 2.o tiro",
                  "jugador=" + std::to_string(g.indiceJugadorActual()) +
                      " tiro=" + std::to_string(a.numeroTiro()));
        registrarConCache(g, cache, 2, false, m);
        comprobar(g.jugadores()[0].frames[0].size() == 2 && g.jugadores()[0].frames[0][1] == 2 &&
                      g.indiceJugadorActual() == 1,
                  "Tras Z el tiro repetido cuenta normal (spare)", m);
    }
    // Dos Z seguidas borran dos tiros; sin tiros avisa.
    {
        BowlingGame g({"A"});
        std::string m;
        g.agregarTiro(10, m);
        g.agregarTiro(3, m);
        const bool z1 = g.deshacerUltimoTiro(m);
        const bool z2 = g.deshacerUltimoTiro(m);
        const bool z3 = g.deshacerUltimoTiro(m);
        comprobar(z1 && z2 && !z3 && g.jugadores()[0].frames[0].empty() &&
                      g.jugadores()[0].frames[1].empty(),
                  "Z varias veces y sin tiros", m);
    }
}

// ------------------------------------------------------------------
// Contrasena de correcciones
// ------------------------------------------------------------------
void pruebasClave() {
    const std::string ruta = "clave_prueba_tmp.dat";
    std::filesystem::remove(ruta);
    using R = ClaveCorreccion::Resultado;
    {
        ClaveCorreccion c(ruta);
        comprobar(c.esInicial(), "clave: sin archivo", "manda la inicial");
        comprobar(c.verificar("CDV2000", 0) == R::CORRECTA, "clave: inicial CDV2000", "correcta");
        comprobar(c.verificar("cdv2000", 0) == R::INCORRECTA, "clave: distingue mayusculas", "");
        comprobar(c.verificar("x", 0) == R::INCORRECTA && c.intentosRestantes() == 1,
                  "clave: 2 fallos", "queda 1 intento");
        comprobar(c.verificar("y", 1000) == R::BLOQUEADA, "clave: 3er fallo", "bloquea");
        comprobar(c.verificar("CDV2000", 20000) == R::BLOQUEADA,
                  "clave: bloqueada 30 s", "ni la buena entra");
        comprobar(c.verificar("CDV2000", 31001) == R::CORRECTA, "clave: tras 30 s", "vuelve");
        std::string err;
        comprobar(!c.cambiar("abc", err), "clave: muy corta", err);
        comprobar(!c.cambiar("con espacio", err), "clave: con espacio", err);
        comprobar(c.cambiar("Pista#7", err), "clave: cambiar", "Pista#7");
        comprobar(c.verificar("CDV2000", 40000) == R::INCORRECTA, "clave: la vieja ya no", "");
        comprobar(c.verificar("Pista#7", 40000) == R::CORRECTA, "clave: la nueva si", "");
    }
    {
        ClaveCorreccion c(ruta);
        comprobar(!c.esInicial() && c.verificar("Pista#7", 0) == R::CORRECTA,
                  "clave: se guarda al cerrar", "archivo");
        std::ifstream f(ruta);
        std::string contenido((std::istreambuf_iterator<char>(f)), {});
        comprobar(contenido.find("Pista#7") == std::string::npos, "clave: archivo sin texto",
                  "solo huella");
    }
    std::filesystem::remove(ruta);
    {
        ClaveCorreccion c(ruta);
        comprobar(c.esInicial() && c.verificar("CDV2000", 0) == R::CORRECTA,
                  "clave: borrar archivo", "vuelve CDV2000");
    }
}

int main() {
    pruebasClave();
    pruebasRepetirTiro();
    pruebasSeguimiento();
    pruebasCasosLimite();
    pruebasSinBola();
    pruebasTiroNulo();
    pruebasTurnoYAviso();
    pruebasPantalla();
    pruebasTablero();
    pruebasCanaleta();
    pruebasAcomodo();
    pruebasCorreccion();
    pruebasMarcador();
    std::printf("\n%s: %d fallo(s)\n", fallos == 0 ? "TODO OK" : "HAY FALLOS", fallos);
    return fallos == 0 ? 0 : 1;
}
