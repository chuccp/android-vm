package com.coke.target;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Matrix;
import android.graphics.SurfaceTexture;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.StateListDrawable;
import android.opengl.EGL14;
import android.opengl.EGLConfig;
import android.opengl.EGLContext;
import android.opengl.EGLDisplay;
import android.opengl.EGLSurface;
import android.opengl.GLES20;
import android.view.Surface;
import android.view.TextureView;
import android.view.View;
import android.widget.ImageView;

import java.nio.ByteBuffer;
import java.util.concurrent.atomic.AtomicInteger;

final class RuntimeGraphicsProbe {
    private RuntimeGraphicsProbe() {}

    static void run(Context context) {
        RuntimeCompletionProbe.check("ui.view_stateful_drawable", () -> {
            ColorDrawable normal = new ColorDrawable(0xff336699);
            ColorDrawable selected = new ColorDrawable(0xff226644);
            StateListDrawable states = new StateListDrawable();
            states.addState(new int[] {android.R.attr.state_selected}, selected);
            states.addState(new int[] {}, normal);
            View view = new View(context);
            view.setBackground(states);
            view.setOnClickListener(ignored -> {});
            view.setOnLongClickListener(ignored -> true);
            if (!view.isClickable() || !view.isLongClickable()) {
                throw new AssertionError("View clickable state");
            }
            view.setSelected(true);
            if (!view.isSelected() || states.getCurrent() != selected) {
                throw new AssertionError("View selected drawable state");
            }
            view.setSelected(false);
            if (states.getCurrent() != normal) {
                throw new AssertionError("View normal drawable state");
            }
            view.setPressed(true);
            if (!view.isPressed()) throw new AssertionError("View pressed state");
            view.setPressed(false);
            if (view.isPressed()) throw new AssertionError("View pressed clear");
            android.widget.FrameLayout hiddenParent =
                    new android.widget.FrameLayout(context);
            hiddenParent.setVisibility(View.INVISIBLE);
            hiddenParent.addView(view);
            if (view.isShown()) throw new AssertionError("View ancestor visibility");
        });
        RuntimeCompletionProbe.check("ui.image_view_state", () -> {
            ImageView image = new ImageView(context);
            image.setBackground(new ColorDrawable(0xff101010));
            image.setSelected(true);
            image.setAlpha(96);
            if (!image.isSelected() || image.getImageAlpha() != 96 ||
                    image.getBackground() == null) {
                throw new AssertionError("ImageView state forwarding");
            }
        });
        RuntimeCompletionProbe.check("graphics.surface_canvas", () -> {
            SurfaceTexture texture = new SurfaceTexture(0);
            AtomicInteger frames = new AtomicInteger();
            texture.setOnFrameAvailableListener(ignored -> frames.incrementAndGet());
            texture.setDefaultBufferSize(32, 24);
            Surface surface = new Surface(texture);
            Canvas canvas = surface.lockCanvas(null);
            if (canvas == null) throw new AssertionError("lockCanvas");
            canvas.drawRGB(12, 34, 56);
            surface.unlockCanvasAndPost(canvas);
            Object bitmap = texture.getClass().getMethod("getBitmap").invoke(texture);
            if (frames.get() != 1 || bitmap == null) {
                throw new AssertionError("frame callback/bitmap");
            }
            surface.release();
            texture.release();
        });
        RuntimeCompletionProbe.check("graphics.texture_transform", () -> {
            TextureView view = new TextureView(context);
            TextureView.SurfaceTextureListener listener =
                    new TextureView.SurfaceTextureListener() {
                        @Override
                        public void onSurfaceTextureAvailable(
                                SurfaceTexture surface, int width, int height) {}

                        @Override
                        public void onSurfaceTextureSizeChanged(
                                SurfaceTexture surface, int width, int height) {}

                        @Override
                        public boolean onSurfaceTextureDestroyed(SurfaceTexture surface) {
                            return true;
                        }

                        @Override
                        public void onSurfaceTextureUpdated(SurfaceTexture surface) {}
                    };
            view.setSurfaceTextureListener(listener);
            Matrix transform = new Matrix();
            view.getTransform(transform);
            if (!view.isAvailable() || view.getSurfaceTexture() == null) {
                throw new AssertionError("TextureView availability");
            }
        });
        RuntimeCompletionProbe.check("graphics.egl_gles", () -> {
            EGLDisplay display = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY);
            int[] version = new int[2];
            RuntimeCompletionProbe.expect(display == null ? 0 : 1, 1);
            int initialized = EGL14.eglInitialize(
                    display, version, 0, version, 1) ? 1 : 0;
            RuntimeCompletionProbe.expect(initialized, 1);
            int[] attributes = {
                    EGL14.EGL_RENDERABLE_TYPE, EGL14.EGL_OPENGL_ES2_BIT,
                    EGL14.EGL_SURFACE_TYPE, EGL14.EGL_PBUFFER_BIT,
                    EGL14.EGL_NONE
            };
            EGLConfig[] configs = new EGLConfig[1];
            int[] count = new int[1];
            int chooseResult = EGL14.eglChooseConfig(display, attributes, 0,
                    configs, 0, 1, count, 0) ? 1 : 0;
            RuntimeCompletionProbe.expect(chooseResult, 1);
            RuntimeCompletionProbe.expect(count[0], 1);
            int[] surfaceAttributes = {
                    EGL14.EGL_WIDTH, 4,
                    EGL14.EGL_HEIGHT, 4,
                    EGL14.EGL_NONE
            };
            EGLSurface surface = EGL14.eglCreatePbufferSurface(
                    display, configs[0], surfaceAttributes, 0);
            int[] contextAttributes = {
                    EGL14.EGL_CONTEXT_CLIENT_VERSION, 2,
                    EGL14.EGL_NONE
            };
            EGLContext eglContext = EGL14.eglCreateContext(
                    display, configs[0], EGL14.EGL_NO_CONTEXT, contextAttributes, 0);
            RuntimeCompletionProbe.expect(surface == null ? 0 : 1, 1);
            RuntimeCompletionProbe.expect(eglContext == null ? 0 : 1, 1);
            int current = EGL14.eglMakeCurrent(
                    display, surface, surface, eglContext) ? 1 : 0;
            RuntimeCompletionProbe.expect(current, 1);
            GLES20.glViewport(0, 0, 4, 4);
            GLES20.glClearColor(0.25f, 0.5f, 0.75f, 1f);
            GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT);
            ByteBuffer pixel = ByteBuffer.allocateDirect(4);
            GLES20.glReadPixels(0, 0, 1, 1, GLES20.GL_RGBA,
                    GLES20.GL_UNSIGNED_BYTE, pixel);
            if (Math.abs((pixel.get(0) & 0xff) - 64) > 3 ||
                    Math.abs((pixel.get(1) & 0xff) - 128) > 3 ||
                    Math.abs((pixel.get(2) & 0xff) - 191) > 3) {
                throw new AssertionError("GL clear readback color");
            }
            RuntimeCompletionProbe.expect(pixel.get(3) & 0xff, 255);
            int vertex = GLES20.glCreateShader(GLES20.GL_VERTEX_SHADER);
            GLES20.glShaderSource(vertex,
                    "attribute vec4 p; void main(){gl_Position=p;}");
            GLES20.glCompileShader(vertex);
            int fragment = GLES20.glCreateShader(GLES20.GL_FRAGMENT_SHADER);
            GLES20.glShaderSource(fragment,
                    "precision mediump float; void main(){gl_FragColor=vec4(1.0);}");
            GLES20.glCompileShader(fragment);
            int[] status = new int[1];
            GLES20.glGetShaderiv(vertex, GLES20.GL_COMPILE_STATUS, status, 0);
            RuntimeCompletionProbe.expect(status[0], GLES20.GL_TRUE);
            GLES20.glGetShaderiv(fragment, GLES20.GL_COMPILE_STATUS, status, 0);
            RuntimeCompletionProbe.expect(status[0], GLES20.GL_TRUE);
            int program = GLES20.glCreateProgram();
            GLES20.glAttachShader(program, vertex);
            GLES20.glAttachShader(program, fragment);
            GLES20.glLinkProgram(program);
            GLES20.glGetProgramiv(program, GLES20.GL_LINK_STATUS, status, 0);
            RuntimeCompletionProbe.expect(status[0], GLES20.GL_TRUE);
            GLES20.glUseProgram(program);
            int error = GLES20.glGetError();
            EGL14.eglMakeCurrent(display, EGL14.EGL_NO_SURFACE,
                    EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_CONTEXT);
            EGL14.eglDestroySurface(display, surface);
            EGL14.eglDestroyContext(display, eglContext);
            EGL14.eglTerminate(display);
            if (error != GLES20.GL_NO_ERROR) {
                throw new AssertionError("GLES error=" + error);
            }
        });
        RuntimeCompletionProbe.check("graphics.egl_window_surface_readback", () -> {
            SurfaceTexture texture = new SurfaceTexture(0);
            texture.setDefaultBufferSize(8, 8);
            Surface surface = new Surface(texture);
            EGLDisplay display = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY);
            int[] version = new int[2];
            if (!EGL14.eglInitialize(display, version, 0, version, 1)) {
                throw new AssertionError("eglInitialize window surface");
            }
            int[] attributes = {
                    EGL14.EGL_RENDERABLE_TYPE, EGL14.EGL_OPENGL_ES2_BIT,
                    EGL14.EGL_SURFACE_TYPE, EGL14.EGL_WINDOW_BIT,
                    EGL14.EGL_NONE
            };
            EGLConfig[] configs = new EGLConfig[1];
            int[] count = new int[1];
            if (!EGL14.eglChooseConfig(display, attributes, 0,
                    configs, 0, 1, count, 0) || count[0] < 1) {
                throw new AssertionError("eglChooseConfig window surface");
            }
            int[] surfaceAttributes = {
                    EGL14.EGL_WIDTH, 8,
                    EGL14.EGL_HEIGHT, 8,
                    EGL14.EGL_NONE
            };
            EGLSurface eglSurface = EGL14.eglCreateWindowSurface(
                    display, configs[0], surface, surfaceAttributes, 0);
            if (eglSurface == EGL14.EGL_NO_SURFACE) {
                throw new AssertionError("eglCreateWindowSurface");
            }
            int[] contextAttributes = {
                    EGL14.EGL_CONTEXT_CLIENT_VERSION, 2,
                    EGL14.EGL_NONE
            };
            EGLContext eglContext = EGL14.eglCreateContext(
                    display, configs[0], EGL14.EGL_NO_CONTEXT, contextAttributes, 0);
            if (!EGL14.eglMakeCurrent(display, eglSurface, eglSurface, eglContext)) {
                throw new AssertionError("window surface makeCurrent");
            }
            GLES20.glViewport(0, 0, 8, 8);
            GLES20.glClearColor(1f, 0f, 0f, 1f);
            GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT);
            if (!EGL14.eglSwapBuffers(display, eglSurface)) {
                throw new AssertionError("window surface swap");
            }
            Object bitmap = texture.getClass().getMethod("getBitmap").invoke(texture);
            if (bitmap == null) throw new AssertionError("window surface bitmap");
            int pixel = (Integer) bitmap.getClass().getMethod("getPixel", int.class, int.class)
                    .invoke(bitmap, 0, 0);
            RuntimeCompletionProbe.expect((pixel >>> 16) & 0xff, 255);
            RuntimeCompletionProbe.expect((pixel >>> 8) & 0xff, 0);
            RuntimeCompletionProbe.expect(pixel & 0xff, 0);
            EGL14.eglMakeCurrent(display, EGL14.EGL_NO_SURFACE,
                    EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_CONTEXT);
            EGL14.eglDestroySurface(display, eglSurface);
            EGL14.eglDestroyContext(display, eglContext);
            EGL14.eglTerminate(display);
            surface.release();
            texture.release();
        });
    }

    static void runExternalSurface(TextureView view) {
        RuntimeCompletionProbe.check("graphics.egl_external_window", () -> {
            long deadline = System.currentTimeMillis() + 10_000;
            while (!view.isAvailable() && System.currentTimeMillis() < deadline) {
                Thread.sleep(50);
            }
            if (!view.isAvailable()) throw new AssertionError("external TextureView unavailable");
            EGLDisplay display = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY);
            int[] version = new int[2];
            if (!EGL14.eglInitialize(display, version, 0, version, 1)) {
                throw new AssertionError("external eglInitialize");
            }
            int[] attributes = {
                    EGL14.EGL_RENDERABLE_TYPE, EGL14.EGL_OPENGL_ES2_BIT,
                    EGL14.EGL_SURFACE_TYPE, EGL14.EGL_WINDOW_BIT,
                    EGL14.EGL_NONE
            };
            EGLConfig[] configs = new EGLConfig[1];
            int[] count = new int[1];
            if (!EGL14.eglChooseConfig(display, attributes, 0,
                    configs, 0, 1, count, 0) || count[0] < 1) {
                throw new AssertionError("external eglChooseConfig");
            }
            Surface surface = new Surface(view.getSurfaceTexture());
            int[] surfaceAttributes = {
                    EGL14.EGL_WIDTH, Math.max(1, view.getWidth()),
                    EGL14.EGL_HEIGHT, Math.max(1, view.getHeight()),
                    EGL14.EGL_NONE
            };
            EGLSurface eglSurface = EGL14.eglCreateWindowSurface(
                    display, configs[0], surface, surfaceAttributes, 0);
            if (eglSurface == EGL14.EGL_NO_SURFACE) {
                throw new AssertionError("external eglCreateWindowSurface");
            }
            int[] contextAttributes = {
                    EGL14.EGL_CONTEXT_CLIENT_VERSION, 2, EGL14.EGL_NONE
            };
            EGLContext context = EGL14.eglCreateContext(
                    display, configs[0], EGL14.EGL_NO_CONTEXT, contextAttributes, 0);
            if (!EGL14.eglMakeCurrent(display, eglSurface, eglSurface, context)) {
                throw new AssertionError("external makeCurrent");
            }
            GLES20.glViewport(0, 0, Math.max(1, view.getWidth()),
                    Math.max(1, view.getHeight()));
            GLES20.glClearColor(0f, 1f, 0f, 1f);
            GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT);
            if (!EGL14.eglSwapBuffers(display, eglSurface)) {
                throw new AssertionError("external swapBuffers");
            }
            EGL14.eglMakeCurrent(display, EGL14.EGL_NO_SURFACE,
                    EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_CONTEXT);
            EGL14.eglDestroySurface(display, eglSurface);
            EGL14.eglDestroyContext(display, context);
            EGL14.eglTerminate(display);
            surface.release();
        });
    }
}
