// JNI side of stub/android/opengl/GLES31.java: hands every call to the real OpenGL ES library
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl31.h>
#include <jni.h>
#include <stdint.h>

#define F(type, name) JNIEXPORT type JNICALL Java_android_opengl_GLES31_##name

F(jboolean, open)(JNIEnv *env, jclass k) {
    PFNEGLGETPLATFORMDISPLAYEXTPROC get = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    EGLDisplay d = get(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, 0);
    if (!eglInitialize(d, 0, 0) || !eglBindAPI(EGL_OPENGL_ES_API)) return 0;
    const EGLint want[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
    EGLContext c = eglCreateContext(d, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, want);
    return c != EGL_NO_CONTEXT && eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c);
}

F(void, glActiveTexture)(JNIEnv *env, jclass k, jint a) {
    glActiveTexture(a);
}

F(void, glAttachShader)(JNIEnv *env, jclass k, jint a, jint b) {
    glAttachShader(a, b);
}

F(void, glBeginQuery)(JNIEnv *env, jclass k, jint a, jint b) {
    glBeginQuery(a, b);
}

F(void, glBindBuffer)(JNIEnv *env, jclass k, jint a, jint b) {
    glBindBuffer(a, b);
}

F(void, glBindBufferBase)(JNIEnv *env, jclass k, jint a, jint b, jint c) {
    glBindBufferBase(a, b, c);
}

F(void, glBindFramebuffer)(JNIEnv *env, jclass k, jint a, jint b) {
    glBindFramebuffer(a, b);
}

F(void, glBindImageTexture)(JNIEnv *env, jclass k, jint a, jint b, jint c, jboolean d, jint e, jint f, jint g) {
    glBindImageTexture(a, b, c, d, e, f, g);
}

F(void, glBindTexture)(JNIEnv *env, jclass k, jint a, jint b) {
    glBindTexture(a, b);
}

F(void, glBindVertexArray)(JNIEnv *env, jclass k, jint a) {
    glBindVertexArray(a);
}

F(void, glBufferData)(JNIEnv *env, jclass k, jint a, jint b, jobject c, jint d) {
    glBufferData(a, b, c ? (*env)->GetDirectBufferAddress(env, c) : 0, d);
}

F(jint, glClientWaitSync)(JNIEnv *env, jclass k, jlong a, jint b, jlong c) {
    return glClientWaitSync((GLsync)(intptr_t)a, b, c);
}

F(void, glCompileShader)(JNIEnv *env, jclass k, jint a) {
    glCompileShader(a);
}

F(jint, glCreateProgram)(JNIEnv *env, jclass k) {
    return glCreateProgram();
}

F(jint, glCreateShader)(JNIEnv *env, jclass k, jint a) {
    return glCreateShader(a);
}

F(void, glDeleteBuffers)(JNIEnv *env, jclass k, jint a, jintArray b, jint c) {
    jint *p = (*env)->GetIntArrayElements(env, b, 0);
    glDeleteBuffers(a, (void *)(p + c));
    (*env)->ReleaseIntArrayElements(env, b, p, 0);
}

F(void, glDeleteFramebuffers)(JNIEnv *env, jclass k, jint a, jintArray b, jint c) {
    jint *p = (*env)->GetIntArrayElements(env, b, 0);
    glDeleteFramebuffers(a, (void *)(p + c));
    (*env)->ReleaseIntArrayElements(env, b, p, 0);
}

F(void, glDeleteProgram)(JNIEnv *env, jclass k, jint a) {
    glDeleteProgram(a);
}

F(void, glDeleteQueries)(JNIEnv *env, jclass k, jint a, jintArray b, jint c) {
    jint *p = (*env)->GetIntArrayElements(env, b, 0);
    glDeleteQueries(a, (void *)(p + c));
    (*env)->ReleaseIntArrayElements(env, b, p, 0);
}

F(void, glDeleteShader)(JNIEnv *env, jclass k, jint a) {
    glDeleteShader(a);
}

F(void, glDeleteSync)(JNIEnv *env, jclass k, jlong a) {
    glDeleteSync((GLsync)(intptr_t)a);
}

F(void, glDeleteTextures)(JNIEnv *env, jclass k, jint a, jintArray b, jint c) {
    jint *p = (*env)->GetIntArrayElements(env, b, 0);
    glDeleteTextures(a, (void *)(p + c));
    (*env)->ReleaseIntArrayElements(env, b, p, 0);
}

F(void, glDeleteVertexArrays)(JNIEnv *env, jclass k, jint a, jintArray b, jint c) {
    jint *p = (*env)->GetIntArrayElements(env, b, 0);
    glDeleteVertexArrays(a, (void *)(p + c));
    (*env)->ReleaseIntArrayElements(env, b, p, 0);
}

F(void, glDisable)(JNIEnv *env, jclass k, jint a) {
    glDisable(a);
}

F(void, glDispatchCompute)(JNIEnv *env, jclass k, jint a, jint b, jint c) {
    glDispatchCompute(a, b, c);
}

F(void, glDrawArrays)(JNIEnv *env, jclass k, jint a, jint b, jint c) {
    glDrawArrays(a, b, c);
}

F(void, glEndQuery)(JNIEnv *env, jclass k, jint a) {
    glEndQuery(a);
}

F(jlong, glFenceSync)(JNIEnv *env, jclass k, jint a, jint b) {
    return (jlong)(intptr_t)glFenceSync(a, b);
}

F(void, glFlush)(JNIEnv *env, jclass k) {
    glFlush();
}

F(void, glFinish)(JNIEnv *env, jclass k) {
    glFinish();
}

F(void, glFramebufferTexture2D)(JNIEnv *env, jclass k, jint a, jint b, jint c, jint d, jint e) {
    glFramebufferTexture2D(a, b, c, d, e);
}

F(void, glGenBuffers)(JNIEnv *env, jclass k, jint a, jintArray b, jint c) {
    jint *p = (*env)->GetIntArrayElements(env, b, 0);
    glGenBuffers(a, (void *)(p + c));
    (*env)->ReleaseIntArrayElements(env, b, p, 0);
}

F(void, glGenFramebuffers)(JNIEnv *env, jclass k, jint a, jintArray b, jint c) {
    jint *p = (*env)->GetIntArrayElements(env, b, 0);
    glGenFramebuffers(a, (void *)(p + c));
    (*env)->ReleaseIntArrayElements(env, b, p, 0);
}

F(void, glGenQueries)(JNIEnv *env, jclass k, jint a, jintArray b, jint c) {
    jint *p = (*env)->GetIntArrayElements(env, b, 0);
    glGenQueries(a, (void *)(p + c));
    (*env)->ReleaseIntArrayElements(env, b, p, 0);
}

F(void, glGenTextures)(JNIEnv *env, jclass k, jint a, jintArray b, jint c) {
    jint *p = (*env)->GetIntArrayElements(env, b, 0);
    glGenTextures(a, (void *)(p + c));
    (*env)->ReleaseIntArrayElements(env, b, p, 0);
}

F(void, glGenVertexArrays)(JNIEnv *env, jclass k, jint a, jintArray b, jint c) {
    jint *p = (*env)->GetIntArrayElements(env, b, 0);
    glGenVertexArrays(a, (void *)(p + c));
    (*env)->ReleaseIntArrayElements(env, b, p, 0);
}

F(jint, glGetError)(JNIEnv *env, jclass k) {
    return glGetError();
}

F(void, glGetIntegerv)(JNIEnv *env, jclass k, jint a, jintArray b, jint c) {
    if (a == 0x8FBB) return;   // Mesa has no disjoint timer
    jint *p = (*env)->GetIntArrayElements(env, b, 0);
    glGetIntegerv(a, p + c);
    (*env)->ReleaseIntArrayElements(env, b, p, 0);
}

F(jstring, glGetProgramInfoLog)(JNIEnv *env, jclass k, jint a) {
    char t[4096] = "";
    glGetProgramInfoLog(a, sizeof t, 0, t);
    return (*env)->NewStringUTF(env, t);
}

F(void, glGetProgramiv)(JNIEnv *env, jclass k, jint a, jint b, jintArray c, jint d) {
    jint *p = (*env)->GetIntArrayElements(env, c, 0);
    glGetProgramiv(a, b, (void *)(p + d));
    (*env)->ReleaseIntArrayElements(env, c, p, 0);
}

F(void, glGetQueryObjectuiv)(JNIEnv *env, jclass k, jint a, jint b, jintArray c, jint d) {
    jint *p = (*env)->GetIntArrayElements(env, c, 0);
    glGetQueryObjectuiv(a, b, (void *)(p + d));
    (*env)->ReleaseIntArrayElements(env, c, p, 0);
}

F(jstring, glGetShaderInfoLog)(JNIEnv *env, jclass k, jint a) {
    char t[4096] = "";
    glGetShaderInfoLog(a, sizeof t, 0, t);
    return (*env)->NewStringUTF(env, t);
}

F(void, glGetShaderiv)(JNIEnv *env, jclass k, jint a, jint b, jintArray c, jint d) {
    jint *p = (*env)->GetIntArrayElements(env, c, 0);
    glGetShaderiv(a, b, (void *)(p + d));
    (*env)->ReleaseIntArrayElements(env, c, p, 0);
}

F(jstring, glGetString)(JNIEnv *env, jclass k, jint a) {
    return (*env)->NewStringUTF(env, (const char *)glGetString(a));
}

F(jint, glGetUniformLocation)(JNIEnv *env, jclass k, jint a, jstring b) {
    const char *s = (*env)->GetStringUTFChars(env, b, 0);
    jint r = glGetUniformLocation(a, s);
    (*env)->ReleaseStringUTFChars(env, b, s);
    return r;
}

F(void, glLinkProgram)(JNIEnv *env, jclass k, jint a) {
    glLinkProgram(a);
}

F(jobject, glMapBufferRange)(JNIEnv *env, jclass k, jint a, jint b, jint c, jint d) {
    void *p = glMapBufferRange(a, b, c, d);
    return p ? (*env)->NewDirectByteBuffer(env, p, c) : 0;
}

F(void, glMemoryBarrier)(JNIEnv *env, jclass k, jint a) {
    glMemoryBarrier(a);
}

F(void, glReadPixels)(JNIEnv *env, jclass k, jint a, jint b, jint c, jint d, jint e, jint f, jobject g) {
    glReadPixels(a, b, c, d, e, f, g ? (*env)->GetDirectBufferAddress(env, g) : 0);
}

F(void, glShaderSource)(JNIEnv *env, jclass k, jint a, jstring b) {
    const char *s = (*env)->GetStringUTFChars(env, b, 0);
    glShaderSource(a, 1, &s, 0);
    (*env)->ReleaseStringUTFChars(env, b, s);
}

F(void, glTexParameteri)(JNIEnv *env, jclass k, jint a, jint b, jint c) {
    glTexParameteri(a, b, c);
}

F(void, glTexStorage2D)(JNIEnv *env, jclass k, jint a, jint b, jint c, jint d, jint e) {
    glTexStorage2D(a, b, c, d, e);
}

F(void, glTexSubImage2D)(JNIEnv *env, jclass k, jint a, jint b, jint c, jint d, jint e, jint f, jint g, jint h, jobject i) {
    glTexSubImage2D(a, b, c, d, e, f, g, h, i ? (*env)->GetDirectBufferAddress(env, i) : 0);
}

F(void, glUniform1f)(JNIEnv *env, jclass k, jint a, jfloat b) {
    glUniform1f(a, b);
}

F(void, glUniform1i)(JNIEnv *env, jclass k, jint a, jint b) {
    glUniform1i(a, b);
}

F(void, glUniform4f)(JNIEnv *env, jclass k, jint a, jfloat b, jfloat c, jfloat d, jfloat e) {
    glUniform4f(a, b, c, d, e);
}

F(void, glUniform2f)(JNIEnv *env, jclass k, jint a, jfloat b, jfloat c) {
    glUniform2f(a, b, c);
}

F(void, glUniform2i)(JNIEnv *env, jclass k, jint a, jint b, jint c) {
    glUniform2i(a, b, c);
}

F(void, glUniformMatrix4fv)(JNIEnv *env, jclass k, jint a, jint b, jboolean c, jfloatArray d, jint e) {
    jfloat *p = (*env)->GetFloatArrayElements(env, d, 0);
    glUniformMatrix4fv(a, b, c, (void *)(p + e));
    (*env)->ReleaseFloatArrayElements(env, d, p, 0);
}

F(jboolean, glUnmapBuffer)(JNIEnv *env, jclass k, jint a) {
    return glUnmapBuffer(a);
}

F(void, glUseProgram)(JNIEnv *env, jclass k, jint a) {
    glUseProgram(a);
}

F(void, glViewport)(JNIEnv *env, jclass k, jint a, jint b, jint c, jint d) {
    glViewport(a, b, c, d);
}
