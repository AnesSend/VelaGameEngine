glad - OpenGL loader
====================

Generated OpenGL 4.0 core loader, vendored so the build needs no network and no
system GL headers (Windows only ships OpenGL 1.1 headers).

Provenance and how to regenerate (glad 2.0.8, Khronos gl.xml):

    pip install glad2
    python3 -m glad --api gl:core=4.0 \
        --extensions "GL_ARB_texture_filter_anisotropic,GL_EXT_texture_filter_anisotropic,GL_KHR_debug,GL_ARB_debug_output,GL_EXT_texture_compression_s3tc,GL_ARB_texture_storage" \
        --out-path <tmp> c

    include/glad/gl.h        -> ThirdParty/glad/include/glad/gl.h
    include/KHR/khrplatform.h-> ThirdParty/glad/include/KHR/khrplatform.h
    src/gl.c                 -> ThirdParty/glad/src/gl.c

4.0 core is the baseline the engine supports: it is the newest version Intel's
Windows driver offers for Ivy Bridge (Intel HD Graphics 4000), see
docs/OpenGLBackend.md. Do not raise the version without checking that table.

The generated files keep their own licences: the loader is WTFPL/CC0-1.0 and the
Khronos headers are Apache-2.0. Only gl.c is compiled; the headers are included
by the OpenGL backend.
