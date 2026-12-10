#pragma once

#include <cstdint>

// ------------------------------------------------------------------
// Configuracion del sistema de deteccion
// ------------------------------------------------------------------

// NMS por clase (asi la caja de la bola no elimina la de un pino)
inline constexpr float NMS_THRESHOLD = 0.4f;

// Con la GPU dedicada la inferencia tarda ~10 ms: se puede detectar en cada cuadro
inline constexpr int PROCESAR_CADA_N_CUADROS = 1;
inline constexpr int CLASES = 3; // 0 = Bola, 1 = Bolo (pino), 2 = Barra barredora

// Umbral de confianza por clase.
// La bola cruza muy rapido y YOLO solo la ve con claridad cuando esta cerca:
// en los videos reales las cuatro tiradas dan 0.66, 0.38, 0.86 y 0.10. Con
// 0.45 se perdian dos tiros. En los videos largos aparecen detecciones sueltas
// de 0.09-0.20 sobre pinos amontonados, pero no fabrican tiros: para armar el
// cierre hace falta un rack en pie y el cierre lo sigue dando la barra.
inline constexpr float UMBRAL_BOLA = 0.08f;
inline constexpr float UMBRAL_BOLO = 0.45f;
inline constexpr float UMBRAL_BARRA = 0.45f;

// Segundo modelo SOLO de pinos (pinos.onnx, exportado de "noboa noboa.pt",
// YOLOv8n de una clase entrenado con fotos A COLOR de la pista y luz azul).
// Si pinos.onnx esta junto al .exe, los pinos salen de ese modelo con el
// cuadro a color (antes del filtro B/N); bolos.onnx sigue dando la bola y la
// barra. Sin el archivo, o con BOLICHEIA_PINOS_COLOR=0, todo queda como antes.
// Umbral propio: BOLICHEIA_UMBRAL_PINO_COLOR.
inline constexpr float UMBRAL_PINO_COLOR = 0.35f;

// Modo de luz al arrancar si no hay luz_pista.txt ni BOLICHEIA_LUZ. Se
// cambia en vivo con la tecla L (con contrasena):
// - luz AZUL: camara a color, pinos de pinos.onnx + franjas rojas del cuello.
// - luz BLANCA: camara en blanco y negro, todo igual que la version estable.
inline constexpr bool LUZ_AZUL_POR_DEFECTO = true;

// Barra por firma de color (rayas magenta / cuerpo azul). Apagada: con la
// luz azul de la pista el "cuerpo azul" puede encenderse con el fondo, y la
// logica de "la barra manda" se ajusto con la barra por movimiento + IA (lo
// que habia en B/N). El movimiento ahora usa la luminancia del cuadro a color.
inline constexpr bool BARRA_POR_COLOR = false;

// Diagrama de pinos del tablero (orientacion de la camara respecto al rack):
// - MAPA_PINOS_ATRAS_ARRIBA: true si la fila de atras (7-8-9-10) se ve ARRIBA
//   en la imagen (camara de frente al rack, como el jugador).
// - MAPA_PINOS_ESPEJO: true si el pino 7 se ve a la DERECHA de la imagen.
// Si el diagrama sale volteado de arriba a abajo, cambiar el primero; si sale
// volteado de izquierda a derecha, el segundo.
inline constexpr bool MAPA_PINOS_ATRAS_ARRIBA = true;
inline constexpr bool MAPA_PINOS_ESPEJO = false;

// Seguimiento del tiro (para saber cuando termina y cuantos pinos cayeron)
inline constexpr int CUADROS_BARRA = 3;          // detecciones de barra para confirmar el barrido
inline constexpr int64_t MS_VENTANA_BARRA = 1200; // margen para juntar esas detecciones
inline constexpr int64_t MS_FIN_BARRIDO = 600;    // sin ver la barra este tiempo: el barrido termino

// Mientras la barra esta bajada (aunque el detector solo la vea a ratos) no se
// actualiza el conteo de pinos: la barredora los tapa y el conteo caeria a 0.
inline constexpr int64_t MS_CONGELAR_CONTEO = 2000;

// Tras registrar un tiro la maquina baja a recolocar los pinos que quedaron.
// Durante ese ciclo no se cuentan pinos: si se cuentan los que baja la maquina,
// el tiro siguiente arranca con un rack inflado y registra mal los caidos.
// La pausa de acomodo es de 14 s despues de CADA tiro (tambien canaleta).
inline constexpr int64_t MS_PAUSA_MAQUINA = 14000;

// Los pinos del fondo pueden quedar tapados por la bola o por otro pino
// durante medio segundo. Una ventana de 600 ms los daba por caidos antes de
// que reaparecieran (falso parcial). Con 1.2 s el parpadeo se absorbe y el
// registro sigue ocurriendo antes de que la maquina baje el rack nuevo.
inline constexpr int64_t MS_ESTABLE_CAIDA = 1200;  // pinos quietos este tiempo antes de cerrar el tiro

// Tiempos del registro (independientes de la tolerancia visual del validador).
// Un pino se da por caido para el marcador cuando deja de verse este tiempo:
// es corto a proposito, porque la barra barredora puede bajar enseguida.
inline constexpr int64_t MS_CAIDA = 450;

// Ventana para medir el rack en pie (los pinos estan quietos, se toleran
// parpadeos de la deteccion). El rack solo crece, nunca se resta.
inline constexpr int64_t MS_RACK = 1200;

// Base minima de un pino en pie, como fraccion del alto del cuadro. Lo que
// queda mas arriba es fondo o maquina. 0.39 es el valor validado con los
// videos (fila trasera ~0.41 a 1080p). Con la camara del foso actual los
// pinos del deck de la maquina quedan en ~0.42 y la fila trasera real en
// ~0.49-0.54: ahi conviene BOLICHEIA_PINO_BASE_MIN=0.45.
inline constexpr double PINO_BASE_MIN = 0.39;

// Contrasena de los atajos de teclado (R, ESC, C, Z, T, 0-9, ENTER, ESPACIO,
// P, L, N y V). Es la misma para las 2 pistas. Se puede cambiar sin compilar con la variable de entorno
// BOLICHEIA_CLAVE (en el .bat: set BOLICHEIA_CLAVE=...). Vacia = sin clave.
inline constexpr const char* CLAVE_ATAJOS = "2026";

// Tablero: false = pantalla completa en modo ventana (ventana maximizada con
// barra de titulo, pedido de Aiden 10/12/2026); true = fullscreen exclusivo.
inline constexpr bool TABLERO_FULLSCREEN = false;

// Pistas que atiende una PC (pedido de Aiden 10/12/2026: el boliche tiene un
// solo monitor para 2 pistas). Con 2, al abrir el programa se abre tambien
// la Pista 2 (otro proceso) y cada tablero ocupa media pantalla; TAB cambia
// la pista que recibe el teclado. BOLICHEIA_PISTAS=1 en el .bat vuelve a una
// sola pista (tablero maximizado como antes).
inline constexpr int NUMERO_PISTAS = 2;
// Dos pistas: cada tablero sin barra de titulo ni bordes, pegado a su mitad
// del monitor completo y encima de la barra de tareas (se ve como un
// fullscreen partido en dos; pedido de Aiden 10/12/2026). false = ventanas
// normales en la mitad del area util, con la barra de tareas visible.
inline constexpr bool DOS_PISTAS_SIN_BORDES = true;

// Jugadores que permite la interfaz de inicio
inline constexpr int MIN_JUGADORES = 1;
// ESC en la configuracion (modo prueba) arranca con estos jugadores.
inline constexpr int JUGADORES_POR_DEFECTO = 4;
inline constexpr int MAX_JUGADORES = 8;

// La ruta la define CMakeLists.txt para no depender del directorio de trabajo
#ifndef BOLICHE_MODEL_PATH
#define BOLICHE_MODEL_PATH "bolos.onnx"
#endif

#ifndef BOLICHE_PINOS_PATH
#define BOLICHE_PINOS_PATH "pinos.onnx"
#endif

// Carpeta con las DLL de CUDA (cuBLAS / cuDNN) que necesita el Execution Provider
#ifndef BOLICHE_CUDA_BIN_PATH
#define BOLICHE_CUDA_BIN_PATH "C:/ort/cuda/bin"
#endif
