/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures and constant values match the Phase 3 class
 * library. Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

/** Projection (parallel or perspective) and the world-to-view transform. */
public class Camera {
    public static final int PARALLEL_PROJECTION = 0;
    public static final int PERSPECTIVE_PROJECTION = 1;

    /* What Renderer hands to native code: see Renderer.PROJ_*. */
    static final int PROJ_PARALLEL_SCALE = 0;
    static final int PROJ_PARALLEL_WH = 1;
    static final int PROJ_PERSPECTIVE_FOV = 2;
    static final int PROJ_PERSPECTIVE_WH = 3;

    private final int policy;
    final int[] view = new int[12];
    int projection;
    int near, far, a, b;

    public Camera(int policy) {
        if (policy != PARALLEL_PROJECTION && policy != PERSPECTIVE_PROJECTION) {
            throw new IllegalArgumentException();
        }
        this.policy = policy;
        view[0] = view[5] = view[10] = 4096;
        if (policy == PARALLEL_PROJECTION) {
            projection = PROJ_PARALLEL_SCALE;
            a = b = 4096;
            far = 32767;
        } else {
            projection = PROJ_PERSPECTIVE_FOV;
            near = 1;
            far = 32767;
            a = 682;        /* 60 degrees, until the application chooses */
        }
    }

    public int getProjectionPolicy() {
        return policy;
    }

    /** Takes a copy of at. */
    public void setViewTransform(AffineTrans3D at) {
        if (at == null) {
            throw new NullPointerException();
        }
        System.arraycopy(at.m, 0, view, 0, 12);
    }

    public AffineTrans3D getViewTransform() {
        return new AffineTrans3D(view);
    }

    public void setParallelWH(int width, int height) {
        if (policy != PARALLEL_PROJECTION) return;
        projection = PROJ_PARALLEL_WH;
        a = width;
        b = height;
    }

    public void setParallelScale(int sx, int sy) {
        if (policy != PARALLEL_PROJECTION) return;
        projection = PROJ_PARALLEL_SCALE;
        a = sx;
        b = sy;
    }

    public void setPerspectiveFOV(int zNear, int zFar, int angle) {
        if (zNear < 1 || zNear > 32766 || zFar < 2 || zFar > 32767 || zNear >= zFar
                || angle < 1 || angle > 2047) {
            throw new IllegalArgumentException();
        }
        if (policy != PERSPECTIVE_PROJECTION) return;
        projection = PROJ_PERSPECTIVE_FOV;
        near = zNear;
        far = zFar;
        a = angle;
    }

    public void setPerspectiveWH(int zNear, int zFar, int width, int height) {
        if (zNear < 1 || zNear > 32766 || zFar < 2 || zFar > 32767 || zNear >= zFar
                || width <= 0 || height <= 0) {
            throw new IllegalArgumentException();
        }
        if (policy != PERSPECTIVE_PROJECTION) return;
        projection = PROJ_PERSPECTIVE_WH;
        near = zNear;
        far = zFar;
        a = width;
        b = height;
    }
}
