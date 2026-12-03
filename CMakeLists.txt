cmake_minimum_required(VERSION 3.21)
project(Librerias_workspace NONE)

add_subdirectory(vitreum)
add_subdirectory(luxel)
add_subdirectory(luxel_2d)   # después de luxel: usa su función luxel_embed_shaders
add_subdirectory(luxel_ui)   # después de luxel_2d
add_subdirectory(luxel_ttf)  # solo std: no depende de nadie
add_subdirectory(luxel_json) # solo std: no depende de nadie (hito J)
add_subdirectory(luxel_3d)   # después de luxel: usa su función luxel_embed_shaders
add_subdirectory(tests/test_1)
add_subdirectory(tests/test_deferred)
add_subdirectory(tests/test_free)
add_subdirectory(tests/test_cameras)
add_subdirectory(tests/test_math)       # cuaterniones (hito A)
add_subdirectory(tests/test_renderer2d)
add_subdirectory(tests/test_renderer3d)
add_subdirectory(tests/test_ui)
add_subdirectory(tests/test_ttf)
add_subdirectory(tests/test_json)
add_subdirectory(tests/test_gltf)    # lector de glTF de luxel_3d (hito GL)
add_subdirectory(tests/test_iria25d)   # lógica del juego sin GPU (hito G)

add_subdirectory(games/iria25d)   # el juego (hito G): usa vitreum, luxel_2d, luxel_3d y luxel_ttf
