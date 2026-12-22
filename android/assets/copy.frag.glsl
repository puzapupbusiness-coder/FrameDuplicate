#extension GL_OES_EGL_image_external_essl3 : require
// Our own copy of a captured picture, top row first
precision highp float;
layout(binding = 0) uniform highp samplerExternalOES captured;
uniform mat4 matrix;      // from SurfaceTexture, expects (0, 0) at the bottom left
uniform vec2 size;
layout(location = 0) out vec4 color;
void main() {
    vec2 uv = gl_FragCoord.xy / size;
    color = vec4(texture(captured, (matrix * vec4(uv.x, 1.0 - uv.y, 0.0, 1.0)).xy).rgb, 1.0);
}
