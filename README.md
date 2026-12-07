# rr3_source_code_deconstruided

Código C++ reconstruido a partir de la ingeniería inversa de **Real Racing 3 14.0.1** (biblioteca `libRealRacing3.so`, ARM64 Android).
Reescribe en C++ legible partes del motor gráfico del juego (texturas, shaders, framebuffers) para poder **compilarlo, ejecutarlo y
probar teorías** sobre cómo funciona el original.

> **Estado.** Todo se dedujo leyendo el pseudocódigo que Ghidra genera del binario, no se tiene el código fuente original. El código se
> prueba con dobles de prueba (un OpenGL falso, un renderizador falso…) y con archivos reales del juego, pero **nada está verificado
> contra el binario ejecutándose**. Lo que se dedujo y no se vio directamente está marcado como *inferido* en los comentarios.

## Contenido

| Carpeta | Qué hay |
|---|---|
| `include/rr3/core/` | `Reader` (lector binario seguro) y `hashCString32` (hash de nombres del motor) |
| `include/rr3/render/`, `src/render/` | Reconstrucción del motor gráfico (ver tabla siguiente) |
| `tests/unit/` | Pruebas unitarias. Usan datos sintéticos: **no necesitan** ningún archivo del juego |
| `tools/real_shaders.cpp` | Programa que carga los shaders y las tablas de features **reales** del juego |
| `data/depot/` | Aquí van los archivos que hay que copiar del teléfono (ver más abajo) |

| Clase | Qué reconstruye |
|---|---|
| `TextureGL` | Texturas OpenGL: creación, filtros, repetición, mipmaps, carga PVR/DDS (con descompresión PVRTC por software como respaldo) y TGA, textura de error y registro como objeto volátil |
| `TextureReader` | Cabeceras PVR v3, PVR antiguo y DDS: formato, caras, niveles y datos de cada nivel; tamaños de todos los formatos (DXT, ETC, ATC, PVRTC, ASTC) |
| `TextureFormatInfo` | Consultas de formato de `mtGLWrapper`: soporte según el dispositivo y constantes GL (tablas del binario) |
| `ShaderGL` | Compilación y enlace de shaders, mensajes de error, caché de binarios de programa y variaciones por *features* (defines comunes + defines de *features* + fuente; shader de error si falla) |
| `ShaderManager` | Registro de shaders: lectura de archivos cifrados, `//%include`, directivas `//%feature`/`//%precompile`/`//%attributeID` y tabla de *features* por dispositivo, final de la recarga de *features* (quita FRAMEBUFFER_FETCH si el driver no lo admite), borrado de variaciones y recreación tras perder el contexto |
| `ShaderBackendGL` | Une `ShaderManager` y `ShaderGL`: un `ShaderGL` por shader cargado (en el original es la propia subclase `mtShaderGL`) |
| `ShaderFeaturesFile` | Formato de los archivos `feats/<dispositivo>.feats` (RC4 + XML) |
| `ShaderFeatureVars` | Las 190 *features* de shader que conoce el motor, en orden |
| `FramebufferGL` | Framebuffers: nueve puntos de adjunto, comprobaciones de tamaño y tipo, FBO adoptados y estado de completitud |
| `RenderbufferGL` | Renderbuffers: formatos de color (tabla del binario), profundidad de 16/24 bits, stencil, profundidad+stencil, MSAA limitado a `GL_MAX_SAMPLES` y renderbuffers adoptados |
| `VolatileManager` | Recursos GL que mueren al perder el contexto: registro de objetos, invalidación y aviso a sus dueños (`VolatileHandler`), todo o paso a paso |
| `IndexBufferGL` | Buffers de índices en modo GPU (con copia en memoria para recrearlos) o en modo cliente, índices de 16/32 bits, caché de enlace, `createInstance` y lista `mtIBManager`; al perder el contexto solo se invalidan los de GPU |
| `VertexBufferGL` | Buffers de vértices: base `mtVertexBuffer` (16 atributos, id), variante sin GL, modo GPU/cliente, tipos de atributo, `mapBuffer`/`unMapBuffer`, restauración tras perder el contexto, fábrica y lista `mtVBManager` |
| `ZlibInflater` | Adaptador real de descompresión sobre zlib (opcional) |
| `ShaderKey.hpp` | Clave de 64 caracteres con la que el juego cifra sus archivos de shader (constante del binario) |

Las direcciones que aparecen en los comentarios (`0x12d73d4`…) son las de **Ghidra**: dirección virtual del `.so` + `0x100000`.

## Compilar y ejecutar las pruebas

Requisitos: compilador C++20 (GCC, Clang o MSVC) y CMake 3.21 o superior. zlib es opcional (sin él no se construyen `rr3_zlib`,
`rr3_zlib_tests` ni `rr3_real_shaders`).

```
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

Sin CMake, por ejemplo con GCC, cada prueba se compila con sus fuentes:

```
g++ -std=c++20 -Iinclude tests/unit/test_framebuffer.cpp src/render/FramebufferGL.cpp -o test_framebuffer
g++ -std=c++20 -Iinclude tests/unit/test_renderbuffer.cpp src/render/RenderbufferGL.cpp src/render/FramebufferGL.cpp -o test_renderbuffer
g++ -std=c++20 -Iinclude tests/unit/test_volatile.cpp src/render/VolatileManager.cpp -o test_volatile
g++ -std=c++20 -Iinclude tests/unit/test_indexbuffer.cpp src/render/IndexBufferGL.cpp src/render/VolatileManager.cpp -o test_indexbuffer
g++ -std=c++20 -Iinclude tests/unit/test_vertexbuffer.cpp src/render/VertexBuffer.cpp src/render/VertexBufferGL.cpp src/render/VolatileManager.cpp -o test_vertexbuffer
g++ -std=c++20 -Iinclude tests/unit/test_render.cpp src/render/TextureGL.cpp src/render/TextureReader.cpp src/render/TextureFormats.cpp src/render/VolatileManager.cpp -o test_render
g++ -std=c++20 -Iinclude tests/unit/test_texture_reader.cpp src/render/TextureReader.cpp src/render/TextureFormats.cpp -o test_texture_reader
g++ -std=c++20 -Iinclude tests/unit/test_shader.cpp src/render/ShaderGL.cpp src/render/VolatileManager.cpp -o test_shader
g++ -std=c++20 -Iinclude tests/unit/test_shader_manager.cpp src/render/ShaderManager.cpp src/render/ShaderFeaturesFile.cpp \n    src/render/ShaderGL.cpp src/render/ShaderBackendGL.cpp src/render/VolatileManager.cpp -o test_shader_manager
```

## Archivos que hacen falta del teléfono (solo para `rr3_real_shaders`)

El código y las pruebas unitarias funcionan sin ellos. Para comprobar la reconstrucción con datos **reales** necesitas copiar dos
carpetas de la instalación de Real Racing 3 en un teléfono Android:

```
Android/data/com.ea.games.r3_row/files/.depot/
```

(en el almacenamiento interno del teléfono; en algunos Android hay que acceder con un ordenador por USB o con `adb pull`). De esa carpeta
`.depot` copia **estas dos subcarpetas** dentro de `data/depot/` de este proyecto:

```
data/depot/
├── Shaders/    <- .depot/Shaders/  (archivos .vsh, .fsh y de include; están cifrados: XOR con una clave + zlib)
└── feats/      <- .depot/feats/    (un <dispositivo>.feats por modelo: AndroidHigh, AndroidLow, iPhone8,2…; RC4 + XML)
```

Con `adb`:

```
adb pull /sdcard/Android/data/com.ea.games.r3_row/files/.depot/Shaders data/depot/Shaders
adb pull /sdcard/Android/data/com.ea.games.r3_row/files/.depot/feats   data/depot/feats
```

No hace falta nada más del teléfono (ni la biblioteca `.so`, ni el APK).

### Ejecutar la verificación con datos reales

```
rr3_real_shaders data/depot AndroidHigh        # también AndroidLow, iPhone8,2, ...
```

Descifra y carga la tabla de *features* del dispositivo y todos los pares de shaders. Resultado esperado con `AndroidHigh`:

```
features: id(FOG)=0 id(MOTION_BLUR_CAMERA_WRITE_ALPHA)=189 soportadas=171 ...
shaders=25 pares=40 errores=0 avisos=0 mensajes=0
variaciones=38 con_discard=10 objetos_volatiles=63
```

Si la reconstrucción de los formatos fuese incorrecta aparecerían errores o avisos. Las variaciones se montan sobre un OpenGL falso: esto comprueba que el texto de los shaders se arma bien, no que compilen en una GPU.

## Qué falta por reconstruir

`getAttributeLayoutIndex`, `toggleVertexArrays`, `mtShaderUniformCacheGL` y el texto de los shaders de error,
`CreateAttachments` y el constructor de `FramebufferGL`, las plantillas `getInstance<…>` de `mtVertexBuffer`, `mtIndexBufferNull`, el descompresor PVRTC por software (`decompressPVRTC`) y que `FramebufferGL`, `RenderbufferGL` y los demás recursos usen `VolatileObject` en lugar de una palabra suelta. Cada cabecera lista, al principio, lo que reconstruye y lo que no.
