#pragma once

#include <cstdint>
#include <string>

// ------------------------------------------------------------------
// Seguimiento de los pinos.
//
// Los puntos se registran en cuanto el conteo baja y se estabiliza (es
// decir, cuando el bolo derriba los pinos). La barra barredora ya NO es
// el disparador del registro: solo confirma que el tiro termino y que se
// puede pasar al siguiente (mismo jugador si el frame sigue abierto, o
// al siguiente jugador si el frame se completo).
//
// La canaleta (0 pinos) es el unico caso que se registra al confirmar la
// barra: si no cayo ningun pino no hay caida que detectar.
// ------------------------------------------------------------------
class SeguimientoTiros {
public:
    // La bola tiene que haber salido de escena este tiempo para cerrar un
    // tiro por canaleta cuando la barra ya estaba a la vista (aparcada).
    static constexpr int64_t MS_POST_BOLA = 1200;
    static constexpr int64_t MS_ENFRIAMIENTO = 900;    // respiro tras un barrido sin tiro
    static constexpr int64_t MS_REARME_RACK = 800;
    static constexpr int64_t MS_MAX_BARRIDO = 8000;

    // Una deteccion de bola no puede armar un tiro para siempre. En la pista
    // real la bola se ve una o dos veces y la barra baja varios segundos
    // despues; 12 s cubren el ciclo mas lento sin dejar que una deteccion de
    // hace medio minuto cierre un tiro que no existe.
    static constexpr int64_t MS_BOLA_VIGENTE = 12000;

    // Un cuadro suelto de "bola" es un reflejo o un falso positivo de la IA
    // (confianza muy baja). La bola real se ve en varios cuadros seguidos,
    // con huecos de decimas de segundo. Se exigen dos cuadros dentro de la
    // ventana para armar el tiro.
    static constexpr int64_t MS_BOLA_CONTINUIDAD = 400;
    static constexpr int CUADROS_BOLA = 2;

    // Caida de pinos sin bola: si el conteo baja de forma sostenida, hubo un
    // tiro aunque YOLO no haya visto la bola. Esa caida no se puede atribuir
    // al bolo con certeza, asi que se registra al confirmar la barra.
    static constexpr int64_t MS_TIRO_POR_CAIDA = 10000;
    static constexpr int64_t MS_RACK_ESTABLE = 1500;

    // Caida sin bola registrada al momento (sin esperar la barra): minimo de
    // pinos caidos y tiempo quieto del conteo.
    static constexpr int MIN_CAIDA_SIN_BOLA = 2;
    static constexpr int64_t MS_ESTABLE_SIN_BOLA = 1500;

    // Los pinos que tumba la bola empiezan a caer dentro de esta ventana desde
    // la ultima bola vista. Una caida que empieza despues es la maquina
    // (deck/barra tras un tiro nulo) y no cuenta como pinos del jugador.
    static constexpr int64_t MS_VENTANA_BOLA_CAIDA = 2500;

    // Un conteo es "foto estable" tras este tiempo sin cambiar.
    static constexpr int64_t MS_FOTO_ESTABLE = 600;

    // Canaleta sin bola vista: la maquina solo baja la barra cuando pasa una
    // bola. Si la barra hace su ciclo (confirmada) sin que caiga ningun pino,
    // con la escena lista para tirar (rack quieto y sin registro ni pausa en
    // los ultimos MS_ESCENA_LISTA), el tiro se registra como 0.
    static constexpr int64_t MS_ESCENA_LISTA = 3000;

    // Rack completo levantado sin bola (la barra manda): si los 10 pinos
    // desaparecen sin que se vea la bola, es la maquina tras una canaleta con
    // bola oscura. Se congela la cuenta y el tiro vale 0 al llegar la barra,
    // con los pinos arriba o ya montados. Si la barra no se detecta en este
    // tiempo, se cierra igual en 0 para que el frame no se corra.
    static constexpr int64_t MS_RACK_LEVANTADO_SIN_BARRA = 7000;

    // 2.o tiro sin bola vista: la barra sola ya no apunta 0 (un parpadeo de
    // la barra cerraba el frame: frame fantasma). El 0 se apunta cuando,
    // despues de esa barra, la maquina pone un rack NUEVO (se ven al menos
    // MIN_RACK_NUEVO pinos y 3 mas de los que esperaba el 2.o tiro) quieto
    // MS_RACK_NUEVO, dentro de MS_CANALETA_PENDIENTE.
    static constexpr int MIN_RACK_NUEVO = 7;
    static constexpr int64_t MS_RACK_NUEVO = 1500;
    static constexpr int64_t MS_CANALETA_PENDIENTE = 25000;

    // Actualiza el estado con el cuadro actual.
    // Devuelve los pinos caidos (nuevos puntos) en cuanto la caida se
    // estabiliza, o -1 si no hay tiro nuevo. En una canaleta devuelve 0 al
    // confirmar la barra.
    //
    // pinosEnPie: conteo normal del validador (mantiene 1.3 s a los pinos caidos).
    // pinosRack: pinos vistos en los ultimos MS_RACK; establece el rack en pie.
    // pinosAhora: pinos vistos en los ultimos MS_CAIDA; es lo que sigue en pie.
    // msUltimoPino: ms desde la ultima vez que se vio un pino (-1 = sin dato).
    // maxEnPie: pinos que deberian seguir en pie segun el marcador. Es un tope
    // para el rack y, al reanudar tras la pausa, la base esperada del tiro.
    // pausaPinos: durante la pausa de acomodo no se cuentan pinos; la barra se
    // sigue procesando para confirmar el cambio de tiro.
    // pieCache: pinos en pie que dejo el PRIMER tiro del frame (10 - caidos),
    // guardados en cache por la aplicacion. Si es valido (>=0) es el TOPE
    // del segundo tiro: los caidos se miden como pinos vistos antes del tiro
    // menos pinos vistos despues, sin superar este tope.
    int actualizar(int pinosEnPie, bool hayBola, bool hayBarra, int64_t ahoraMs,
                   int pinosRack = -1, int pinosAhora = -1, int64_t msUltimoPino = -1,
                   int maxEnPie = 10, bool pausaPinos = false, int pieCache = -1);

    bool tiroEnCurso() const { return tiroEnCurso_; }
    bool enBarrido() const { return enBarrido_; }
    bool pendiente() const { return puntosRegistrados_; }
    bool puntosPendientes() const { return puntosRegistrados_; }
    int rack() const { return pinosAntes_; }
    int vistosRack() const { return vistosRack_; }
    int ultimoSinBarra() const { return ultimoSinBarra_; }
    int antesPendiente() const { return antesBarrido_; }
    int despuesPendiente() const { return despuesBarrido_; }

    // La barra confirmo el fin del tiro. Se entrega una sola vez; la
    // aplicacion registra los puntos primero y luego llama a este evento
    // para avanzar el turno. Devuelve false si no hay cambio nuevo.
    bool tomarCambioTurno();

    // Diagnostico: entrega el detalle del ultimo evento (una vez).
    bool tomarUltimoCierre(std::string& texto);

    // El operador registro el tiro con el teclado: se olvida el tiro que la
    // vision tuviera en curso para no registrarlo dos veces. enPieEsperado es
    // lo que el marcador espera en pie para el tiro siguiente.
    void tiroManual(int64_t ahoraMs, int enPieEsperado);

    // true si el ultimo registro se hizo al terminar la pausa (el tiro quedo
    // pendiente durante ella). La aplicacion no abre otra pausa por el.
    bool registroAlReanudar() const { return registroAlReanudar_; }

    // true si el ultimo registro fue una canaleta deducida del ciclo de la
    // barra, sin ver la bola. La aplicacion avisa al operador (tecla C).
    bool registroSinBola() const { return registroSinBola_; }

    // Vuelve al estado inicial (partida nueva).
    void reiniciar();

private:
    void aviso(const std::string& texto, int64_t ahoraMs);
    bool caidaDentroDeVentana() const;
    int registrarCaidos(int caidos, int enPieDespues, int64_t ahoraMs);
    void confirmarCambio(int64_t ahoraMs);

    bool tiroEnCurso_ = false;        // la bola armo un tiro; aun no hay puntos
    bool enBarrido_ = false;          // la barra confirmo el tiro actual
    bool bolaVista_ = false;          // se vio la bola desde el ultimo barrido
    int pinosAntes_ = 0;              // tope de pinos en pie (10, cache o rack)
    int ultimoEstable_ = -1;          // ultimo conteo quieto MS_FOTO_ESTABLE
    int vistosRack_ = 0;              // maximo de pinos VISTOS desde el ultimo
                                       // tiro: base medida de los caidos
    int ultimoSinBarra_ = -1;         // ultimo conteo medido sin la barra
    int pieAntesBarra_ = -1;          // pinos en pie antes de que la barredora
                                       // tocara los pinos (los que tumba la
                                       // barra no son puntos del jugador)
    int cuadrosBarra_ = 0;            // detecciones de barra en la ventana
    int64_t ultimoCambioSinBarraMs_ = 0; // ultimo cambio de conteo sin barra
    int64_t ultimoAvisoMs_ = 0;       // ultimo aviso de barrido sin tiro
    int64_t primeraBarraMs_ = 0;      // inicio de la ventana de detecciones
    int64_t ultimaBarraMs_ = 0;       // ultimo cuadro con la barra en escena
    int64_t ultimaBolaMs_ = 0;        // ultimo cuadro con la bola en escena
    int64_t ultimaBolaValidaMs_ = 0;  // ultima bola confirmada (>= CUADROS_BOLA)
    int bolaCuadros_ = 0;             // cuadros seguidos con la bola en escena
    int64_t ultimaCaidaMs_ = 0;       // ultima caida sostenida del conteo
    bool barraPresente_ = false;      // la barra ya estaba antes de este cuadro
    int64_t barraApareceMs_ = 0;      // cuando aparecio la barra
    int64_t pendienteDesdeMs_ = 0;    // cuando se registraron los puntos
    bool puntosRegistrados_ = false;  // puntos emitidos, falta confirmar barra
    bool cambioConfirmado_ = false;   // la barra ya confirmo este tiro
    bool cambioTurno_ = false;        // evento pendiente para la aplicacion
    int antesBarrido_ = 0;            // rack antes del tiro registrado
    int despuesBarrido_ = 0;          // pinos en pie tras el tiro
    bool permiteSoloBola_ = false;    // la bola sola puede cerrar (canaleta)
    int64_t enfriamientoMs_ = 0;      // no confirmar otro barrido hasta aqui
    int64_t registroMs_ = 0;          // cuando se registraron los puntos
    int countAlRegistrar_ = 0;        // pinos que quedaron tras ese tiro
    int64_t ignorarRackHastaMs_ = 0;  // no recontar pinos viejos como rack
    bool pausaPinos_ = false;         // pausa de acomodo en curso
    bool rackLevantado_ = false;      // los 10 se fueron sin bola: el tiro vale 0
    int64_t rackLevantadoMs_ = 0;     // cuando se detecto
    int caidosCongelados_ = 0;        // lo que tumbo el jugador antes del levante
    int estableAntesDeCero_ = -1;     // ultimo conteo quieto (>0) antes de llegar a 0
    bool cambioSinBarra_ = false;     // la pausa termino sin ver la barra del tiro
    bool canaletaPendiente_ = false;  // 2.o tiro: barra sin bola, falta ver el rack nuevo
    int64_t canaletaPendienteMs_ = 0;
    int64_t rackNuevoDesdeMs_ = 0;    // rack nuevo (mas pinos que los esperados) a la vista
    bool conteoAlArmarValido_ = false; // se midio el conteo al armar el tiro
    int conteoAlArmar_ = 0;            // pinos vistos al armar el tiro
    bool registroAlReanudar_ = false;  // registro hecho al salir de la pausa
    int64_t inicioCaidaMs_ = 0;        // cuando empezo a bajar el conteo del tiro
    int64_t escenaDesdeMs_ = 0;        // ultimo registro / fin de pausa / tiro manual
    bool barraEnEscenaLista_ = false;  // la barra llego con el rack quieto y listo
    bool registroSinBola_ = false;     // ultimo registro: canaleta por ciclo de barra
    bool cierreNuevo_ = false;
    std::string cierreTexto_;
};
