# rmw::model — a companion of one's own: reads a 3D model (glTF 2.0, one .glb file, from anywhere), strictly, and
# draws it as the companions of ours are, into the same picture, from the same pose. No Win32 here: the pictures on a
# model are opened by whoever asks (the bar uses WIC).

rmw_add_library(model
    SOURCES
        src/Build.cpp
        src/Clips.cpp
        src/Glb.cpp
        src/Life.cpp
        src/Words.cpp
    PUBLIC_DEPS
        rmw::bar
        rmw::base
        rmw::domain
    PRIVATE_DEPS
        rmw::json
)

# What runs at every frame.
rmw_add_pixels(rmw_model SOURCES src/Draw.cpp src/Move.cpp DEPS rmw::bar rmw::base rmw::domain)
