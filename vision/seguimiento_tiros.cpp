#include "vision/seguimiento_tiros.h"

#include "configuracion.h"

#include <algorithm>

namespace {

int limitar(int valor, int minimo, int maximo) {
    return std::max(minimo, std::min(valor, maximo));
}

} // namespace

int SeguimientoTiros::actualizar(int pinosEnPie, bool hayBola, bool hayBarra, int64_t ahoraMs,
                                 int pinosRack, int pinosAhora, int64_t msUltimoPino,
                                 int maxEnPie, bool pausaPinos, int pieCache,
                                 int pinosLevantados) {
    if (pinosEnPie < 0) return -1;      // sin informacion de pinos
    if (maxEnPie < 0 || maxEnPie > 10) maxEnPie = 10;
    if (escenaDesdeMs_ == 0) escenaDesdeMs_ = ahoraMs;   // arranque: escena aun no lista

    // ------------------------------------------------------------------
    // Reanudacion tras la pausa de acomodo. La maquina ya recoloco los
    // pinos: se toma como base lo que el marcador espera en pie. Asi el
    // tiro siguiente puede puntuar aunque el validador tarde 0.5 s en
    // volver a confirmar el rack.
    // ------------------------------------------------------------------
    if (!pausaPinos && pausaPinos_) {
        pausaPinos_ = false;
        registroAlReanudar_ = false;
        escenaDesdeMs_ = ahoraMs;

        // Tiro armado por la bola que no se llego a registrar: la pausa del
        // primer tiro la inicio la barra antes de que la caida se
        // estabilizara y la barra no junto suficientes detecciones para
        // cerrarlo. Antes se borraba sin aviso; ahora se registra con la foto
        // tomada antes del barrido (misma regla que el cierre por barra).
        if (tiroEnCurso_ && bolaVista_ && !puntosRegistrados_ && pinosAntes_ > 0) {
            int piePre = (pieAntesBarra_ >= 0) ? pieAntesBarra_ : ultimoSinBarra_;
            if (piePre < 0) piePre = conteoAlArmarValido_ ? conteoAlArmar_ : 0;
            piePre = limitar(piePre, 0, pinosAntes_);
            const int base = std::min(vistosRack_, pinosAntes_);
            const bool cayo = (!conteoAlArmarValido_ || piePre < conteoAlArmar_) &&
                              caidaDentroDeVentana();
            const int caidos = cayo ? limitar(base - piePre, 0, 10) : 0;
            registrarCaidos(caidos, piePre, ahoraMs);
            cierreTexto_ += " [registrado al terminar la pausa]";
            // La barra ya se vio (fue la que inicio la pausa): confirma el
            // cambio de tiro en el mismo paso.
            confirmarCambio(ahoraMs);
            registroAlReanudar_ = true;
            return caidos;
        }

        if (puntosRegistrados_) {
            // La barra no se vio en toda la pausa. Los puntos ya estan
            // registrados; el marcador conserva el cambio de tiro pendiente
            // y lo confirmara al registrar el proximo tiro.
            puntosRegistrados_ = false;
            cambioConfirmado_ = false;
            aviso("Pausa sin barra: cambio de tiro pendiente", ahoraMs);
        }
        pinosAntes_ = maxEnPie;
        ultimoSinBarra_ = maxEnPie;
        // La maquina recoloco los pinos: lo visto antes de la pausa ya no
        // sirve. La base medida se reconstruye con lo que la IA vea ahora.
        vistosRack_ = 0;
        ultimoEstable_ = -1;
        pieAntesBarra_ = -1;
        ultimoCambioSinBarraMs_ = ahoraMs;
        ultimaCaidaMs_ = 0;
        tiroEnCurso_ = false;
        bolaVista_ = false;
        bolaCuadros_ = 0;
        ultimaBolaMs_ = 0;
        ultimaBolaValidaMs_ = 0;
        pendienteDesdeMs_ = 0;
        conteoAlArmarValido_ = false;
        levantadosMaquina_ = 0;
        inicioBajadaMs_ = 0;
        conteoAntesBajada_ = -1;
        levantadosMs_ = 0;
        if (!hayBarra) {
            enBarrido_ = false;
            cuadrosBarra_ = 0;
            cambioConfirmado_ = false;
        }
    }
    pausaPinos_ = pausaPinos;

    // ------------------------------------------------------------------
    // Conteo del rack y pinos que siguen en pie
    // ------------------------------------------------------------------
    int rack = (pinosRack >= 0) ? pinosRack : pinosEnPie;
    rack = limitar(rack, 0, maxEnPie);
    int ahoraCuenta = (pinosAhora >= 0) ? pinosAhora : rack;
    ahoraCuenta = limitar(ahoraCuenta, 0, maxEnPie);

    if (!pausaPinos) {
        // Ultimo conteo medido SIN barra: es la referencia fiable de lo que
        // queda en pie justo antes de que la barredora tape los pinos.
        // Mientras la barra esta bajada no se actualiza: cuando parpadea, la
        // barra tapa los pinos, el detector deja de verlos y el conteo caeria
        // a 0 aunque sigan de pie. Si los pinos se ven, el conteo si es fiable
        // (una deteccion suelta de la barra no debe congelarlo).
        const bool barraReciente = (ultimaBarraMs_ > 0) &&
                                   (ahoraMs - ultimaBarraMs_ <= MS_CONGELAR_CONTEO);
        const bool pinosVisiblesAhora = (msUltimoPino >= 0) &&
                                        (msUltimoPino <= MS_CAIDA);
        if (!hayBarra && (!barraReciente || pinosVisiblesAhora)) {
            if (ultimoSinBarra_ != ahoraCuenta) {
                // Solo una caida que llega despues de un rack estable indica
                // un tiro. Al arrancar la maquina sube pinos (0 -> 10) y un
                // parpadeo de validacion no debe fabricar un tiro.
                if (ultimoSinBarra_ >= 0 && ahoraCuenta < ultimoSinBarra_ &&
                    (ahoraMs - ultimoCambioSinBarraMs_) >= MS_RACK_ESTABLE) {
                    ultimaCaidaMs_ = ahoraMs;
                }
                ultimoSinBarra_ = ahoraCuenta;
                cambioPrevioMs_ = ultimoCambioSinBarraMs_;
                ultimoCambioSinBarraMs_ = ahoraMs;
            }
        }
        // Ultimo conteo que se mantuvo quieto MS_FOTO_ESTABLE: es la foto que
        // vale si la barra entra sin bola en juego (la barra puede tapar los
        // pinos unos cuadros antes de que el detector la reconozca).
        if (!hayBarra && ultimoSinBarra_ >= 0 &&
            (ahoraMs - ultimoCambioSinBarraMs_) >= MS_FOTO_ESTABLE) {
            ultimoEstable_ = ultimoSinBarra_;
        }

        // Inicio de una bajada del conteo quieto (sin barra). Si la barra
        // aparece enseguida, la bajada era la barra tapando los pinos.
        if (!hayBarra) {
            if (ultimoEstable_ >= 0 && ahoraCuenta < ultimoEstable_) {
                if (inicioBajadaMs_ == 0) {
                    inicioBajadaMs_ = ahoraMs;
                    conteoAntesBajada_ = ultimoEstable_;
                    estableAntesBajadaMs_ = cambioPrevioMs_;
                }
            } else {
                inicioBajadaMs_ = 0;
                conteoAntesBajada_ = -1;
            }
        }

        // La bola sigue en escena: la foto de "lo que queda antes de la
        // barra" se actualiza con ella. Cuando la bola se va la foto queda
        // fija: lo que la barredora tumbe despues no son puntos del jugador.
        if (pieAntesBarra_ >= 0 && hayBola && pinosVisiblesAhora) {
            pieAntesBarra_ = ahoraCuenta;
        }

        // Rack en pie: el maximo visto desde el ultimo tiro. Tras registrar
        // un tiro se ignora un momento el rack para no recontar los pinos que
        // acaban de caer (siguen en la ventana de MS_RACK).
        if (ahoraMs >= ignorarRackHastaMs_ && rack > pinosAntes_) pinosAntes_ = rack;

        // Deck de la maquina sin bola vista (version-5). Si los pinos que
        // desaparecen lo hicieron subiendo derechos y juntos, es la maquina
        // levantandolos tras un tiro nulo (la bola oscura no se vio). Se
        // guarda el maximo medido: el validador olvida esos pinos a los 1.3 s
        // y el registro sin bola llega despues.
        if (levantadosMs_ > 0 && (ahoraMs - levantadosMs_) > MS_TIRO_POR_CAIDA) {
            levantadosMaquina_ = 0;
            levantadosMs_ = 0;
        }
        if (pinosLevantados > 0 && !bolaVista_ && !puntosRegistrados_) {
            levantadosMaquina_ = std::max(levantadosMaquina_, pinosLevantados);
            levantadosMs_ = ahoraMs;
        }

        // Base MEDIDA: maximo de pinos que la IA vio de verdad desde el ultimo
        // tiro (ventana MS_RACK, asi los parpadeos no la bajan). Los caidos se
        // calculan con esta base y con lo que se ve despues: un pino que la
        // IA no ve no cuenta ni antes ni despues, y no se convierte en un
        // pino derribado. pinosAntes_ (10, cache o rack) queda solo como tope.
        if (ahoraMs >= ignorarRackHastaMs_ && rack > vistosRack_) vistosRack_ = rack;

        // Rack nuevo: el marcador espera los 10 pinos y la maquina los
        // coloco. La IA a veces solo valida 7 (pinos quemados por la luz),
        // asi que la base debe ser 10 o el primer tiro contaria de menos.
        // Solo se hace con la escena estable y con la mayoria de los pinos
        // a la vista, para no inventar un rack completo a mitad de partida.
        const bool rackEstable =
            (ahoraMs - ultimoCambioSinBarraMs_) >= MS_RACK_ESTABLE;
        if (maxEnPie >= 10 && !tiroEnCurso_ && !puntosRegistrados_ && !hayBarra &&
            rackEstable && pinosVisiblesAhora && rack >= 5) {
            pinosAntes_ = 10;
        }

        // La bola se procesa tambien con la barra a la vista: hay
        // instalaciones donde la barra queda aparcada delante de los pinos.
        if (hayBola) {
            // Un solo cuadro con "bola" no arma el tiro: los reflejos y la
            // maquina dejan cajas sueltas de confianza muy baja. La bola real
            // se mantiene varios cuadros; dos dentro de la ventana bastan.
            if (bolaCuadros_ == 0 ||
                (ahoraMs - ultimaBolaMs_) > MS_BOLA_CONTINUIDAD) {
                bolaCuadros_ = 0;
            }
            ++bolaCuadros_;
            ultimaBolaMs_ = ahoraMs;
            if (bolaCuadros_ >= CUADROS_BOLA) ultimaBolaValidaMs_ = ahoraMs;

            if (bolaCuadros_ >= CUADROS_BOLA && pinosAntes_ > 0 &&
                !puntosRegistrados_) {
                if (!tiroEnCurso_) {
                    // Al armar el tiro se fija la base: en un rack nuevo son
                    // 10 pinos; en el segundo tiro, lo que el marcador espera
                    // como maximo y lo que se ve. Si el marcador esperaba mas
                    // pinos de los que hay (un conteo anterior se paso), se
                    // baja la base para no fabricar una caida inexistente.
                    if (pieCache >= 0) {
                        // Cache del primer tiro: la base es exactamente lo
                        // que dejo ese tiro (0 = strike, rack nuevo de 10).
                        // La deteccion del segundo tiro se compara contra
                        // esta base para registrar los verdaderos caidos.
                        pinosAntes_ = (pieCache == 0) ? 10 : pieCache;
                    } else if (maxEnPie >= 10 && rack >= 5) {
                        pinosAntes_ = 10;
                    } else if (pinosVisiblesAhora && rack > 0) {
                        pinosAntes_ = std::min(pinosAntes_, rack);
                    } else if (ultimoSinBarra_ >= 0) {
                        // Sin pinos a la vista, la ultima medida fiable es la
                        // referencia (p. ej. 0 si ya no queda ninguno).
                        pinosAntes_ = std::min(pinosAntes_, ultimoSinBarra_);
                    }
                    conteoAlArmarValido_ = pinosVisiblesAhora;
                    conteoAlArmar_ = ahoraCuenta;
                    inicioCaidaMs_ = 0;
                    // La caida se mide desde que aparece la bola: el hueco
                    // que ya existia entre la base y el conteo no es un tiro.
                    ultimoCambioSinBarraMs_ = ahoraMs;
                }
                bolaVista_ = true;
                tiroEnCurso_ = true;
            }
        }
        // La bola caduca: una deteccion vieja no puede seguir armando el tiro.
        if (bolaVista_ && (ahoraMs - ultimaBolaMs_) > MS_BOLA_VIGENTE) {
            bolaVista_ = false;
            tiroEnCurso_ = false;
        }

        // ------------------------------------------------------------------
        // Puntos al caer los pinos. La bola armo el tiro y el conteo bajo de
        // forma sostenida: se registra en ese instante, sin esperar la barra.
        // ------------------------------------------------------------------
        // Condicion del jugador: la caida solo cuenta si en ese momento no
        // estaba bajando la barredora. Si se vio barra hace poco, el descenso
        // puede ser de la barredora: no se registra aqui, se decidira en el
        // cierre con la foto tomada antes de que la barra tocara los pinos.
        const int baseMedida = std::min(vistosRack_, pinosAntes_);

        // ------------------------------------------------------------------
        // Ventana bola -> caida. Los pinos que tumba la bola empiezan a caer
        // poco despues de verla; si el conteo empieza a bajar MAS TARDE, es
        // la maquina (deck/barra) llevandose los pinos tras un tiro nulo:
        // se registra el tiro como 0 en lugar de contarlos como caidos.
        // ------------------------------------------------------------------
        if (tiroEnCurso_ && !puntosRegistrados_) {
            const bool bajo = ahoraCuenta < baseMedida &&
                              (!conteoAlArmarValido_ || ahoraCuenta < conteoAlArmar_);
            if (!bajo) {
                inicioCaidaMs_ = 0;          // parpadeo recuperado
            } else if (inicioCaidaMs_ == 0) {
                inicioCaidaMs_ = ahoraMs;    // empieza la caida
            }
            if (inicioCaidaMs_ > 0 && bolaVista_ && !caidaDentroDeVentana()) {
                const int enPie = conteoAlArmarValido_ ? conteoAlArmar_ : baseMedida;
                const int r = registrarCaidos(0, enPie, ahoraMs);
                cierreTexto_ += " [caida tardia: la maquina, tiro nulo]";
                return r;
            }
        }

        if (!puntosRegistrados_ && !hayBarra && !barraReciente && tiroEnCurso_ &&
            pinosAntes_ > 0 &&
            ahoraCuenta < baseMedida &&
            (!conteoAlArmarValido_ || ahoraCuenta < conteoAlArmar_) &&
            (ahoraMs - ultimoCambioSinBarraMs_) >= MS_ESTABLE_CAIDA) {
            const int caidos = baseMedida - ahoraCuenta;
            return registrarCaidos(caidos, ahoraCuenta, ahoraMs);
        }

        // Caida SIN bola: la IA no vio la bola (rapida o tapada) pero el
        // conteo bajo de golpe despues de un rack estable y se quedo quieto.
        // Se registra sin esperar la barra, con la misma regla de vistos
        // antes - vistos despues. Se exigen MIN_CAIDA_SIN_BOLA pinos: un solo
        // pino que deja de verse puede ser un parpadeo de la IA; ese caso
        // sigue esperando la barra.
        const bool caidaSinBolaReciente =
            (ultimaCaidaMs_ > 0) && (ahoraMs - ultimaCaidaMs_ <= MS_TIRO_POR_CAIDA);
        if (!puntosRegistrados_ && !tiroEnCurso_ && !hayBarra && !barraReciente &&
            caidaSinBolaReciente && pinosAntes_ > 0 &&
            (baseMedida - ahoraCuenta) >= MIN_CAIDA_SIN_BOLA &&
            (ahoraMs - ultimoCambioSinBarraMs_) >= MS_ESTABLE_SIN_BOLA) {
            const int bruto = baseMedida - ahoraCuenta;
            if (levantadosMaquina_ > 0) {
                // Los pinos que subio el deck siguen en pie para el jugador:
                // solo cuentan los que cayeron de otra forma.
                const int levantados = std::min(levantadosMaquina_, bruto);
                const int caidos = bruto - levantados;
                const int r = registrarCaidos(caidos, baseMedida - caidos, ahoraMs);
                cierreTexto_ += " [sin bola: la maquina levanto " + std::to_string(levantados) +
                                " pinos" + (caidos == 0 ? ", tiro nulo]" : "]");
                return r;
            }
            const int r = registrarCaidos(bruto, ahoraCuenta, ahoraMs);
            cierreTexto_ += " [sin bola detectada]";
            return r;
        }
    }

    // ------------------------------------------------------------------
    // Barra barredora: solo confirma que el tiro termino. Se procesa
    // tambien durante la pausa de acomodo, para no perder el cambio de
    // turno si la barra baja mientras la maquina recoloca.
    // ------------------------------------------------------------------
    if (hayBarra && !barraPresente_) {
        barraApareceMs_ = ahoraMs;
        // Caida pegada a la barra (version-5): la bajada empezo hace muy poco,
        // es la barra tapando los pinos. Para la foto y la escena se usa el
        // conteo quieto de ANTES de esa bajada.
        // Con la bola vista, una caida que empieza justo despues de ella es
        // el tiro real aunque la barra llegue pronto; solo una caida lejos de
        // la bola (bola fantasma) se atribuye a la barra.
        const bool caidaJuntoBola =
            ultimaBolaValidaMs_ > 0 && inicioBajadaMs_ > 0 &&
            (inicioBajadaMs_ - ultimaBolaValidaMs_) <= MS_BOLA_CAIDA_REAL;
        const bool caidaPegada = !puntosRegistrados_ && inicioBajadaMs_ > 0 &&
                                 conteoAntesBajada_ >= 0 && !caidaJuntoBola &&
                                 (ahoraMs - inicioBajadaMs_) <= MS_CAIDA_PEGADA_BARRA;
        const int64_t quietoDesde =
            caidaPegada ? estableAntesBajadaMs_ : ultimoCambioSinBarraMs_;
        const int64_t quietoHasta = caidaPegada ? inicioBajadaMs_ : ahoraMs;
        // Escena lista para tirar al llegar la barra: rack quieto, sin un
        // registro, pausa o tiro manual reciente. Solo asi un ciclo de barra
        // sin caida se puede tomar como canaleta.
        barraEnEscenaLista_ =
            !puntosRegistrados_ && (ahoraMs - escenaDesdeMs_) >= MS_ESCENA_LISTA &&
            (quietoHasta - quietoDesde) >= MS_RACK_ESTABLE;
        // Foto de lo que queda ANTES de que la barredora toque los pinos:
        // es la referencia para no sumar como puntos lo que tumbe la barra.
        const bool visiblesBarra = (msUltimoPino >= 0) && (msUltimoPino <= MS_CAIDA);
        if (!tiroEnCurso_ && ultimoEstable_ >= 0) {
            // Sin bola en juego: lo que se ve al detectar la barra puede estar
            // ya tapado por ella (o incluir pinos de la maquina). Vale el
            // ultimo conteo que estuvo quieto antes de que llegara.
            pieAntesBarra_ = ultimoEstable_;
        } else {
            pieAntesBarra_ = visiblesBarra ? ahoraCuenta : ultimoSinBarra_;
        }
        if (caidaPegada) {
            pieAntesBarra_ = std::max(pieAntesBarra_, conteoAntesBajada_);
            aviso("Pinos tapados por la barra al bajar: no cuentan como caida", ahoraMs);
        }
        inicioBajadaMs_ = 0;
        conteoAntesBajada_ = -1;
    }
    barraPresente_ = hayBarra;

    if (hayBarra) {
        ultimaBarraMs_ = ahoraMs;

        // Si la barra se queda a la vista mucho tiempo, se rearma el cierre
        // para no bloquear los tiros siguientes.
        if (enBarrido_ && registroMs_ > 0 &&
            (ahoraMs - registroMs_) >= MS_MAX_BARRIDO) {
            enBarrido_ = false;
            cambioConfirmado_ = false;
            cuadrosBarra_ = 0;
        }

        if (!enBarrido_ && !cambioConfirmado_) {
            if (cuadrosBarra_ == 0 || (ahoraMs - primeraBarraMs_) > MS_VENTANA_BARRA) {
                primeraBarraMs_ = ahoraMs;
                cuadrosBarra_ = 0;
            }
            ++cuadrosBarra_;

            // En la pista real la barra a veces solo se detecta en cuadros
            // sueltos. Si los puntos ya estan registrados, o la bola armo el
            // tiro y los pinos no se ven, un solo cuadro es suficiente.
            const bool sinPinosVisibles = (msUltimoPino >= 0) &&
                                          (msUltimoPino > MS_CAIDA);
            const bool cuentaQuieta =
                (ahoraMs - ultimoCambioSinBarraMs_) >= MS_ESTABLE_CAIDA;
            // Bola ya fuera de escena: la canaleta del 2.o tiro (pinos a la
            // vista, sin pausa) tambien cierra con una sola deteccion.
            const bool bolaSeFue =
                tiroEnCurso_ && bolaVista_ && (ahoraMs - ultimaBolaMs_) >= MS_POST_BOLA;
            const bool cierreRapido =
                (tiroEnCurso_ || puntosRegistrados_) &&
                (sinPinosVisibles || pausaPinos_ || bolaSeFue) && cuentaQuieta;
            const int necesarios = cierreRapido ? 1 : CUADROS_BARRA;

            if (cuadrosBarra_ >= necesarios) {
                cuadrosBarra_ = 0;

                if (ahoraMs >= enfriamientoMs_) {
                    // Foto de lo que queda. Con la barra aparcada los pinos
                    // siguen a la vista y el conteo reciente es fiable. Si la
                    // barra los tapa, se usa el ultimo conteo medido sin
                    // barra, antes de que el barrido los ocultara.
                    const bool pinosVisiblesAhora =
                        (msUltimoPino >= 0) && (msUltimoPino <= MS_CAIDA);
                    int despues = (pinosVisiblesAhora || ultimoSinBarra_ < 0)
                                      ? ahoraCuenta
                                      : ultimoSinBarra_;
                    despues = limitar(despues, 0, pinosAntes_);
                    despues = std::min(despues, maxEnPie);

                    if (!puntosRegistrados_) {
                        const bool caidaReciente =
                            (ultimaCaidaMs_ > 0) &&
                            (ahoraMs - ultimaCaidaMs_ <= MS_TIRO_POR_CAIDA);
                        // Solo hay caida si el conteo bajo desde que se armo
                        // el tiro (o si la caida acaba de ocurrir sin bola).
                        // El hueco que ya existia entre la base y la IA no es
                        // un tiro: evita fabricar puntos al reanudar la pausa.
                        const bool cayoDesdeElArme =
                            !conteoAlArmarValido_ || (despues < conteoAlArmar_) ||
                            caidaReciente;
                        // Los puntos del jugador son los que cayeron ANTES de
                        // que la barredora tocara los pinos: la foto tomada al
                        // bajar la barra (pieAntesBarra_) excluye lo que la
                        // propia barra tumba despues.
                        const int piePreBarrido =
                            (pieAntesBarra_ >= 0)
                                ? limitar(pieAntesBarra_, 0, pinosAntes_)
                                : despues;
                        // Misma regla que la caida: base medida (lo que la
                        // IA vio en pie) menos lo que se ve antes del barrido.
                        const int baseCierre = std::min(vistosRack_, pinosAntes_);
                        // Con la bola en juego solo cuenta una caida que
                        // empezo dentro de la ventana de la bola.
                        const bool caidaDeLaBola = !tiroEnCurso_ || caidaDentroDeVentana();
                        int caidos =
                            (cayoDesdeElArme && caidaDeLaBola)
                                ? limitar(baseCierre - piePreBarrido, 0, 10)
                                : 0;
                        // Sin bola vista, los pinos que subio el deck no son
                        // del jugador (version-5): se descuentan.
                        const bool maquinaSinBola =
                            !tiroEnCurso_ && levantadosMaquina_ > 0 && caidos > 0;
                        if (maquinaSinBola) {
                            caidos = std::max(0, caidos - levantadosMaquina_);
                            despues = limitar(baseCierre - caidos, 0, pinosAntes_);
                        }
                        const bool rackRecuperado =
                            (pinosRack >= 0) && (pinosRack >= pinosAntes_);
                        permiteSoloBola_ =
                            (ahoraMs - barraApareceMs_ <= MS_VENTANA_BARRA) ||
                            (bolaVista_ &&
                             (ahoraMs - ultimaBolaMs_ >= MS_POST_BOLA));

                        // Se registra si hubo un tiro real:
                        //   - cayeron pinos y se vio la bola
                        //   - cayeron pinos aunque YOLO no viera la bola: el
                        //     conteo bajo despues de un rack estable. Se exige
                        //     que el rack NO se haya recuperado antes del
                        //     barrido: si los pinos "caidos" reaparecen, era
                        //     la maquina recolocando.
                        //   - no cayo ninguno pero la bola salio de escena
                        //     (canaleta)
                        const bool sinBolaCercana =
                            (ultimaBolaValidaMs_ == 0) ||
                            ((ahoraMs - ultimaBolaValidaMs_) <= MS_TIRO_POR_CAIDA);
                        const bool registra =
                            (pinosAntes_ > 0) &&
                            ((maquinaSinBola && caidaReciente && sinBolaCercana) ||
                             (caidos > 0 &&
                              (tiroEnCurso_ ||
                               (caidaReciente && !rackRecuperado &&
                                sinBolaCercana))) ||
                             (caidos == 0 && tiroEnCurso_ && bolaVista_ &&
                              permiteSoloBola_));

                        if (registra) {
                            registrarCaidos(caidos, despues, ahoraMs);
                            if (maquinaSinBola)
                                cierreTexto_ += caidos == 0
                                    ? " [sin bola: la maquina levanto los pinos, tiro nulo]"
                                    : " [sin bola: se descontaron pinos que levanto la maquina]";
                            // El mismo barrido que permitio medir la
                            // canaleta confirma el cambio de tiro.
                            confirmarCambio(ahoraMs);
                            return caidos;
                        }

                        // Canaleta sin bola vista: la barra hizo su ciclo con
                        // la escena lista y no cayo ningun pino. La maquina
                        // solo baja la barra si paso una bola: es un 0.
                        if (!tiroEnCurso_ && caidos == 0 && barraEnEscenaLista_ &&
                            pinosAntes_ > 0 && vistosRack_ > 0) {
                            registrarCaidos(0, despues, ahoraMs);
                            confirmarCambio(ahoraMs);
                            registroSinBola_ = true;
                            cierreTexto_ = "Puntos: rack=" + std::to_string(antesBarrido_) +
                                           " caidos=0 [ciclo de barra sin bola: canaleta]";
                            cierreNuevo_ = true;
                            return 0;
                        }
                    }

                    if (puntosRegistrados_) {
                        confirmarCambio(ahoraMs);
                    } else {
                        // Barra a la vista sin tiro (p. ej. esperando al
                        // jugador): no cierra nada. Tras un respiro puede
                        // volver a confirmar.
                        enfriamientoMs_ = ahoraMs + MS_ENFRIAMIENTO;
                        // Lo que tumbe o tape esta barra no es una caida del
                        // jugador: se olvida la ultima medida para que, al
                        // irse la barra, el hueco no parezca un tiro sin bola.
                        ultimaCaidaMs_ = 0;
                        ultimoSinBarra_ = -1;
                        aviso("Barrido sin tiro: rack=" +
                                  std::to_string(pinosAntes_) +
                                  " enPie=" + std::to_string(despues) +
                                  " bola=" + (bolaVista_ ? "si" : "no"),
                              ahoraMs);
                    }
                }
            }
        }
    } else {
        // La barra se fue: el barrido termino y se puede confirmar el
        // proximo tiro.
        if (enBarrido_ && (ahoraMs - ultimaBarraMs_ > MS_FIN_BARRIDO)) {
            enBarrido_ = false;
            cuadrosBarra_ = 0;
            cambioConfirmado_ = false;
        }
        if (cuadrosBarra_ > 0 &&
            (ahoraMs - primeraBarraMs_) > MS_VENTANA_BARRA) {
            cuadrosBarra_ = 0;
        }
    }

    return -1;
}

bool SeguimientoTiros::caidaDentroDeVentana() const {
    if (inicioCaidaMs_ <= 0) return false;
    // Referencia: ultima bola confirmada (2+ cuadros). Si no la hay, la
    // ultima deteccion suelta.
    const int64_t bola = (ultimaBolaValidaMs_ > 0) ? ultimaBolaValidaMs_ : ultimaBolaMs_;
    if (bola <= 0) return false;
    return (inicioCaidaMs_ - bola) <= MS_VENTANA_BOLA_CAIDA;
}

void SeguimientoTiros::tiroManual(int64_t ahoraMs, int enPieEsperado) {
    // El operador registro el tiro con el teclado: el tiro que la vision
    // tuviera armado (o una caida aun sin estabilizar) ya esta en el
    // marcador. Se olvida para no registrarlo otra vez.
    if (enPieEsperado < 0 || enPieEsperado > 10) enPieEsperado = 10;
    tiroEnCurso_ = false;
    bolaVista_ = false;
    bolaCuadros_ = 0;
    ultimaBolaMs_ = 0;
    ultimaBolaValidaMs_ = 0;
    ultimaCaidaMs_ = 0;
    conteoAlArmarValido_ = false;
    puntosRegistrados_ = false;
    cambioConfirmado_ = false;
    cambioTurno_ = false;
    pendienteDesdeMs_ = 0;
    pinosAntes_ = enPieEsperado;
    vistosRack_ = 0;
    ultimoEstable_ = -1;
    ultimoSinBarra_ = -1;
    pieAntesBarra_ = -1;
    ultimoCambioSinBarraMs_ = ahoraMs;
    ignorarRackHastaMs_ = ahoraMs + MS_RACK;
    registroAlReanudar_ = false;
    registroSinBola_ = false;
    inicioCaidaMs_ = 0;
    escenaDesdeMs_ = ahoraMs;
    levantadosMaquina_ = 0;
    inicioBajadaMs_ = 0;
    conteoAntesBajada_ = -1;
    levantadosMs_ = 0;
    cierreTexto_ = "Tiro manual: seguimiento reiniciado (no se registra otra vez)";
    cierreNuevo_ = true;
}

int SeguimientoTiros::registrarCaidos(int caidos, int enPieDespues, int64_t ahoraMs) {
    caidos = limitar(caidos, 0, 10);
    enPieDespues = limitar(enPieDespues, 0, 10);

    registroAlReanudar_ = false;
    registroSinBola_ = false;
    inicioCaidaMs_ = 0;
    escenaDesdeMs_ = ahoraMs;
    antesBarrido_ = pinosAntes_;
    despuesBarrido_ = enPieDespues;
    puntosRegistrados_ = true;
    cambioConfirmado_ = false;
    registroMs_ = ahoraMs;
    pendienteDesdeMs_ = ahoraMs;
    countAlRegistrar_ = enPieDespues;
    pinosAntes_ = enPieDespues;
    ultimoSinBarra_ = enPieDespues;
    vistosRack_ = enPieDespues;
    ultimoEstable_ = enPieDespues;
    pieAntesBarra_ = -1;
    ultimoCambioSinBarraMs_ = ahoraMs;
    ignorarRackHastaMs_ = ahoraMs + MS_RACK;
    tiroEnCurso_ = false;
    bolaVista_ = false;
    bolaCuadros_ = 0;
    ultimaCaidaMs_ = 0;
    conteoAlArmarValido_ = false;
    levantadosMaquina_ = 0;
    inicioBajadaMs_ = 0;
    conteoAntesBajada_ = -1;
    levantadosMs_ = 0;

    cierreTexto_ = "Puntos: rack=" + std::to_string(antesBarrido_) +
                   " enPie=" + std::to_string(enPieDespues) +
                   " caidos=" + std::to_string(caidos) +
                   " (registrados al caer los pinos)";
    cierreNuevo_ = true;
    return caidos;
}

void SeguimientoTiros::confirmarCambio(int64_t ahoraMs) {
    cambioTurno_ = true;
    cambioConfirmado_ = true;
    enBarrido_ = true;
    puntosRegistrados_ = false;
    pendienteDesdeMs_ = 0;
    tiroEnCurso_ = false;
    bolaVista_ = false;
    bolaCuadros_ = 0;
    ultimaBolaMs_ = 0;
    ultimaBolaValidaMs_ = 0;
    ultimaCaidaMs_ = 0;
    registroMs_ = ahoraMs;
    escenaDesdeMs_ = ahoraMs;
    pinosAntes_ = countAlRegistrar_;
    ultimoSinBarra_ = countAlRegistrar_;
    vistosRack_ = countAlRegistrar_;
    ultimoEstable_ = countAlRegistrar_;
    pieAntesBarra_ = -1;
    ultimoCambioSinBarraMs_ = ahoraMs;
    ignorarRackHastaMs_ = ahoraMs + MS_RACK;
    conteoAlArmarValido_ = false;

    cierreTexto_ = "Barra: cambio de tiro confirmado (en pie=" +
                   std::to_string(countAlRegistrar_) + ")";
    cierreNuevo_ = true;
}

bool SeguimientoTiros::tomarCambioTurno() {
    if (!cambioTurno_) return false;
    cambioTurno_ = false;
    return true;
}

bool SeguimientoTiros::tomarUltimoCierre(std::string& texto) {
    if (!cierreNuevo_) return false;
    texto = cierreTexto_;
    cierreNuevo_ = false;
    return true;
}

void SeguimientoTiros::reiniciar() {
    tiroEnCurso_ = false;
    enBarrido_ = false;
    bolaVista_ = false;
    bolaCuadros_ = 0;
    pinosAntes_ = 0;
    vistosRack_ = 0;
    ultimoEstable_ = -1;
    ultimoSinBarra_ = -1;
    pieAntesBarra_ = -1;
    cuadrosBarra_ = 0;
    ultimoCambioSinBarraMs_ = 0;
    ultimoAvisoMs_ = 0;
    primeraBarraMs_ = 0;
    ultimaBarraMs_ = 0;
    ultimaBolaMs_ = 0;
    ultimaBolaValidaMs_ = 0;
    ultimaCaidaMs_ = 0;
    barraPresente_ = false;
    barraApareceMs_ = 0;
    pendienteDesdeMs_ = 0;
    puntosRegistrados_ = false;
    cambioConfirmado_ = false;
    cambioTurno_ = false;
    antesBarrido_ = 0;
    despuesBarrido_ = 0;
    permiteSoloBola_ = false;
    enfriamientoMs_ = 0;
    registroMs_ = 0;
    countAlRegistrar_ = 0;
    ignorarRackHastaMs_ = 0;
    pausaPinos_ = false;
    conteoAlArmarValido_ = false;
    conteoAlArmar_ = 0;
    registroAlReanudar_ = false;
    inicioCaidaMs_ = 0;
    levantadosMaquina_ = 0;
    inicioBajadaMs_ = 0;
    conteoAntesBajada_ = -1;
    levantadosMs_ = 0;
    escenaDesdeMs_ = 0;
    barraEnEscenaLista_ = false;
    registroSinBola_ = false;
    cierreNuevo_ = false;
    cierreTexto_.clear();
}

void SeguimientoTiros::aviso(const std::string& texto, int64_t ahoraMs) {
    if (ahoraMs - ultimoAvisoMs_ < 3000) return;
    ultimoAvisoMs_ = ahoraMs;
    cierreTexto_ = texto;
    cierreNuevo_ = true;
}
