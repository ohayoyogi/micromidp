// SPDX-License-Identifier: MIT
/*
 * Violet Pass, original MIT-licensed example for microMIDP.
 * See the accompanying LICENSE.
 */
package com.micromidp.m3d;

/** Fixed-step race, software-rendered at a 240 x 320 logical resolution. */
public final class Circuit implements Scene {
    private static final int SEGMENT = 192;
    private static final int SEGMENTS = 144;
    static final int COURSE = SEGMENT * SEGMENTS;
    static final int LAPS = 3;
    private static final int ROAD = 329;
    private static final int CAMERA = 535;
    private static final int VIEW = SEGMENT * 31;
    private static final int[] CAR_COLORS = {0x65e0f0, 0xfb8649, 0xf9db6f, 0xba90ef};
    private static final String[] CAR_NAMES = {"YOU", "SOL", "ION", "ASH"};
    private static final int[] PATH_X = new int[SEGMENTS], PATH_Z = new int[SEGMENTS],
            PATH_Y = new int[SEGMENTS], NORMAL_X = new int[SEGMENTS],
            NORMAL_Z = new int[SEGMENTS];
    static { makeCourse(); }
    private static final String[] NUMBER = {"0","1","2","3","4","5","6","7","8","9"};
    private static final String[] RANK = {"", "1ST", "2ND", "3RD", "4TH"};
    private static final int TITLE = 0, COUNTDOWN = 1, RACING = 2, FINISH = 3;
    private static final int INK = 0x141428, ICE = 0x7cf7fa, WHITE = 0xfff6e5;
    private static final int[] SKY = {
        0x201d43, 0x292347, 0x34294f, 0x412d54, 0x51355a, 0x694160, 0x864d69, 0xa65e70
    };
    private static final int[] FAR_RIDGE = {88,82,87,68,81,95,87,74,83,71,49,62,79,88,76,67,87,95,84,69,72};
    private static final int[] NEAR_RIDGE = {105,96,88,82,102,109,108,96,87,101,118,113,92,100,112,118,94,90,105,108,93};

    private final int[] rival = new int[3];
    private final int[] rivalFinish = new int[3];
    private final int[] rivalFraction = new int[3];
    private int phase, clock, progress, speed, side, lateral, lastLap, best, lapStarted;
    private int countdown, boost, cells, contact, result;
    private boolean paused;

    // Camera values, recomputed each render without object allocation.
    private int eyeS, eyeY, eyeX, eyeZ, viewX, viewZ, tangent;
    private int shapeX, shapeZ, shapeSin, shapeCos;

    public Circuit() { reset(TITLE); }

    private void reset(int next) {
        phase = next;
        countdown = 90;
        clock = progress = speed = side = lateral = lastLap = best = lapStarted = 0;
        boost = contact = result = 0;
        cells = 100;
        paused = false;
        for (int i = 0; i < rival.length; i++) {
            rival[i] = 150 + (i >>> 1) * 145;
            rivalFinish[i] = rivalFraction[i] = 0;
        }
    }

    public void step(int held, int pressed) {
        if ((pressed & RESET) != 0) { reset(COUNTDOWN); return; }
        if (phase == TITLE || phase == FINISH) {
            if ((pressed & FIRE) != 0) reset(COUNTDOWN);
            return;
        }
        if ((pressed & STAR) != 0) paused = !paused;
        if (paused) return;
        if (phase == COUNTDOWN) {
            if (--countdown == 0) phase = RACING;
            return;
        }

        clock++;
        if (contact > 0) contact--;
        if (boost > 0) boost--;
        if ((pressed & FIRE) != 0 && cells >= 35 && boost == 0 && speed > 32) {
            cells -= 35;
            boost = 53;
        }
        boolean gravel = abs(side) > ROAD - 31;
        int limit = gravel ? 52 : boost > 0 ? 120 : 97;
        if ((held & DOWN) != 0) speed -= 6;
        else if ((held & UP) != 0 || boost > 0) {
            if (speed < limit) speed += boost > 0 ? 4 : 2;
        } else speed -= 2;
        if (speed > limit) speed = max(limit, speed - 3);
        if (speed < 0) speed = 0;
        if (clock % 7 == 0 && cells < 100 && !gravel && boost == 0 && speed > 48) cells++;

        int steer = ((held & RIGHT) != 0 ? 1 : 0) - ((held & LEFT) != 0 ? 1 : 0);
        int target = steer * min(17, speed / 5);
        lateral = (lateral * 2 + target) / 3;
        // Curvature pushes the car toward the outside. Low speed and lift-off make it easier.
        int drift = clamp((bendAt(progress) / 2050) * speed / 49000, -7, 7);
        side = clamp(side + lateral - drift, -ROAD - 139, ROAD + 139);
        if (abs(side) >= ROAD + 136 && speed > 28) speed -= 3;

        int old = progress;
        int newProgress = old + speed;
        for (int i = 0; i < rival.length; i++) {
            if (rivalFinish[i] != 0) continue;
            int previous = rival[i];
            int v = 77 + i * 3 + Fixed.sin((previous / 33) + i * 1139) / 512;
            // Brief grid rollout, then independent lines and paces.
            rival[i] += min(v, 10 + clock * 2);
            if (rival[i] >= COURSE * LAPS) {
                rivalFinish[i] = clock;
                rivalFraction[i] = (COURSE * LAPS - previous) * 1024 / (rival[i] - previous);
            }
            int gap = rival[i] - newProgress;
            if (contact == 0 && gap > -36 && gap < 87 &&
                    abs(lane(i, rival[i]) - side) < 78 && speed > 24) {
                side += side >= lane(i, rival[i]) ? 22 : -22;
                speed -= 19;
                newProgress = old + speed;
                contact = 24;
            }
        }
        progress = newProgress;
        if (old / COURSE != progress / COURSE) {
            lastLap = clock - lapStarted;
            lapStarted = clock;
            if (best == 0 || lastLap < best) best = lastLap;
        }
        if (progress >= COURSE * LAPS) {
            int fraction = (COURSE * LAPS - old) * 1024 / (progress - old);
            result = 1;
            for (int i = 0; i < rival.length; i++) {
                if (rivalFinish[i] != 0 && (rivalFinish[i] < clock ||
                        (rivalFinish[i] == clock && rivalFraction[i] <= fraction))) result++;
            }
            progress = COURSE * LAPS;
            phase = FINISH;
        }
    }

    private static int mapAngle(int s) {
        int loop = s % COURSE;
        if (loop < 0) loop += COURSE;
        return loop * 4096 / COURSE;
    }

    /**
     * Build one closed, non-circular world-space spline and resample it at
     * roughly even arc lengths. Every instance uses the same continuous loop.
     */
    private static void makeCourse() {
        final int count = 1024;
        int[] x = new int[count+1], z = new int[count+1], d = new int[count+1];
        for (int i = 0; i <= count; i++) {
            int a = 4*i + 286;
            int r = 4300 + (Fixed.cos(2*a+180)*650 + Fixed.sin(3*a+730)*460
                            + Fixed.cos(4*a+150)*171 >> 12);
            x[i] = r * Fixed.cos(a) >> 12;
            z[i] = r * Fixed.sin(a) >> 12;
            if (i != 0) {
                int dx = x[i]-x[i-1], dz = z[i]-z[i-1];
                d[i] = d[i-1] + Fixed.sqrt(dx*dx + dz*dz);
            }
        }
        int n = 0;
        for (int j = 0; j < SEGMENTS; j++) {
            int target = d[count] * j / SEGMENTS;
            while (d[n+1] <= target) n++;
            int span = d[n+1]-d[n], t = target-d[n];
            PATH_X[j] = x[n] + (x[n+1]-x[n])*t/span;
            PATH_Z[j] = z[n] + (z[n+1]-z[n])*t/span;
            int a = j*4096/SEGMENTS;
            PATH_Y[j] = (Fixed.sin(2*a+230)*128 + Fixed.sin(3*a+1460)*60 +
                         Fixed.sin(5*a+200)*29) >> 12;
        }
        for (int j = 0; j < SEGMENTS; j++) {
            int p = mod(j-1, SEGMENTS), q = mod(j+1, SEGMENTS);
            int fx = PATH_X[q]-PATH_X[p], fz = PATH_Z[q]-PATH_Z[p];
            int len = Fixed.sqrt(fx*fx+fz*fz);
            NORMAL_X[j] = fz*4096/len;
            NORMAL_Z[j] = -fx*4096/len;
        }
    }

    private static int onPath(int[] array, int s) {
        int p = mod(s, COURSE);
        int j = p / SEGMENT;
        int a = array[j], b = array[(j+1)%SEGMENTS];
        return a + (b-a)*(p%SEGMENT)/SEGMENT;
    }

    private static int altitude(int s) { return onPath(PATH_Y, s); }

    private static int bendAt(int s) {
        int nx = onPath(NORMAL_X, s), nz = onPath(NORMAL_Z, s);
        return (onPath(NORMAL_X, s + 490) - onPath(NORMAL_X, s - 490)) * nz
             - (onPath(NORMAL_Z, s + 490) - onPath(NORMAL_Z, s - 490)) * nx;
    }

    private static int lane(int i, int s) {
        return (i == 0 ? -162 : i == 1 ? 143 : 74) +
                (Fixed.sin(mapAngle(s) * 3 + i * 1170) * 59 >> 12);
    }

    public void render(Surface g) {
        int s = progress;
        int step = s / SEGMENT;
        eyeS = s - CAMERA;
        int cx = onPath(PATH_X,s), cz = onPath(PATH_Z,s);
        int cameraNx = onPath(NORMAL_X,s), cameraNz = onPath(NORMAL_Z,s);
        int behindX = cx + cameraNz * CAMERA / 4096;
        int behindZ = cz - cameraNx * CAMERA / 4096;
        eyeX = behindX + cameraNx * (2 * side / 3) / 4096;
        eyeZ = behindZ + cameraNz * (2 * side / 3) / 4096;
        eyeY = altitude(s) - 244;
        int vx = onPath(PATH_X,s+256) - behindX;
        int vz = onPath(PATH_Z,s+256) - behindZ;
        int len = Fixed.sqrt(vx*vx+vz*vz);
        viewX = vx * 4096 / len;
        viewZ = vz * 4096 / len;
        tangent = viewX / 24;
        g.clear(SKY[0]);
        scenicSky(g);
        g.perspective(120, 107, 271, 78, VIEW);

        // Road is a 3D ribbon in camera space; roadsides and cars share the depth buffer.
        for (int j = step + 29; j >= step - 3; j--) {
            int a = j * SEGMENT;
            int b = a + SEGMENT;
            int index = mod(j, SEGMENTS);
            int stripe = (j & 1) == 0 ? 0xe891d0 : 0xfff1dc;
            int terrain = ((j / 3) & 1) == 0 ? 0x31334f : 0x343653;
            // Slight separation keeps wide ground ribbons below the road in banked turns.
            roadStrip(g, a, b, -1780, -ROAD-20, -3, terrain);
            roadStrip(g, a, b, ROAD+20, 1780, -3, terrain);
            ribbon(g, a, b, -ROAD-24, -ROAD, stripe);
            ribbon(g, a, b, ROAD, ROAD+24, stripe);
            ribbon(g, a, b, -ROAD, ROAD, (j & 1) == 0 ? 0x55566c : 0x505169);
            if ((j & 3) == 0) ribbonRaised(g, a + 34, b - 39, -7, 7, 0xaaa9bb);
            if (index == 0) {
                for (int k = 0; k < 12; k++) {
                    int x1 = -ROAD + (k * ROAD * 2) / 12;
                    int x2 = -ROAD + ((k + 1) * ROAD * 2) / 12;
                    ribbonRaised(g, a + 8, a + 40, x1, x2, (k & 1) == 0 ? WHITE : INK);
                    ribbonRaised(g, a + 40, a + 72, x1, x2, (k & 1) != 0 ? WHITE : INK);
                }
                arch(g, a);
            }
            if (index % 3 == 1) {
                int x = 475 + (index * 177 % 1280);
                tree(g, a + 53, (index & 1) == 0 ? x : -x, 210 + index * 61 % 410);
                if ((index & 3) == 1) tree(g, a + 139, x + 590, 180 + index * 29 % 360);
            }
            if ((index & 3) == 2) {
                pillar(g, a + 55, -ROAD-78, 4);
                pillar(g, a + 55, ROAD+78, 4);
            }
            if (index % 18 == 4 || index % 18 == 7) {
                int turn = bendAt(a+3*SEGMENT);
                if (abs(turn) > 2400000) bendSign(g, a, turn > 0 ? 1 : -1);
            }
            if ((index & 7) == 0 || (index & 7) == 3) {
                int margin = (index*193 % 7)*65 + ROAD+236;
                rock(g, a+96, (index & 1) == 0 ? margin : -margin, 78+index*43%148);
            }
        }

        for (int i = 0; i < rival.length; i++) {
            int rp = rival[i];
            if (rp >= eyeS - 85 && rp <= eyeS + VIEW) {
                car(g, rp, lane(i, rp), CAR_COLORS[i + 1], (i & 1) == 0 ? -6 : 6, false);
            }
        }
        car(g, progress, side, CAR_COLORS[0], lateral, boost > 0);
        drawHud(g);
    }

    private void scenicSky(Surface g) {
        for (int i = 0; i < SKY.length; i++) g.rect(0, i * 16, 240, 16, SKY[i]);
        // Raster ellipse is a backdrop; no overlap with the 3D z-buffer.
        int sx = 184 - tangent / 15;
        for (int y = -21; y <= 21; y++) {
            int w = 21;
            while (w * w + y * y > 21 * 21) w--;
            int col = y < -5 ? 0xffce8e : (y & 3) == 1 ? 0xf1a17e : 0xffb888;
            g.rect(sx - w, 54 + y, 2 * w + 1, 1, col);
        }
        for (int i = 0; i < 18; i++) {
            int x = (i * 59 + 23) % 240, y = (i * 37 + 11) % 63;
            if (x < sx-25 || x > sx+25 || y < 36) g.rect(x, y, 1, 1, 0xc5b0cf);
        }
        ridge(g, FAR_RIDGE, 0x51425d, 0x9e819d, tangent / 20, 8);
        ridge(g, NEAR_RIDGE, 0x353650, 0x6b617e, tangent / 11, 3);
        g.rect(0, 127, 240, 193, 0x30314c);
    }

    private static void ridge(Surface g, int[] heights, int dark, int light, int shift, int snow) {
        for (int x = 0; x < 240; x++) {
            int fine = mod(x * 16 + shift * 16, heights.length * 13 * 16);
            int a = fine / (13 * 16);
            int f = fine % (13 * 16);
            int h = heights[a] + (heights[(a + 1) % heights.length] - heights[a]) * f / (13 * 16);
            g.rect(x, h, 1, 129-h, dark);
            if (h < 88) g.rect(x, h, 1, min(88-h, snow + (x * 11 & 3)), light);
        }
    }

    private int viewRight(int s, int offset) {
        int x = onPath(PATH_X,s) + onPath(NORMAL_X,s)*offset/4096 - eyeX;
        int z = onPath(PATH_Z,s) + onPath(NORMAL_Z,s)*offset/4096 - eyeZ;
        return (x*viewZ - z*viewX) >> 12;
    }

    private int viewForward(int s, int offset) {
        int x = onPath(PATH_X,s) + onPath(NORMAL_X,s)*offset/4096 - eyeX;
        int z = onPath(PATH_Z,s) + onPath(NORMAL_Z,s)*offset/4096 - eyeZ;
        return (x*viewX + z*viewZ) >> 12;
    }

    private void orientShape(int s, int offset) {
        shapeX = viewRight(s,offset);
        shapeZ = viewForward(s,offset);
        int fx = -onPath(NORMAL_Z,s), fz = onPath(NORMAL_X,s);
        shapeSin = (fx*viewZ-fz*viewX)>>12;
        shapeCos = (fx*viewX+fz*viewZ)>>12;
    }

    private int shapeRight(int x, int z) {
        return shapeX + ((x-shapeX)*shapeCos + (z-shapeZ)*shapeSin >> 12);
    }

    private int shapeForward(int x, int z) {
        return shapeZ + ((z-shapeZ)*shapeCos - (x-shapeX)*shapeSin >> 12);
    }

    private void poly4(Surface g, int ax, int ay, int az, int bx, int by, int bz,
                       int cx, int cy, int cz, int dx, int dy, int dz, int col) {
        g.quad(shapeRight(ax,az),ay,shapeForward(ax,az), shapeRight(bx,bz),by,shapeForward(bx,bz),
               shapeRight(cx,cz),cy,shapeForward(cx,cz), shapeRight(dx,dz),dy,shapeForward(dx,dz),col);
    }

    private void poly3(Surface g, int ax, int ay, int az, int bx, int by, int bz,
                       int cx, int cy, int cz, int col) {
        g.triangle(shapeRight(ax,az),ay,shapeForward(ax,az), shapeRight(bx,bz),by,shapeForward(bx,bz),
                   shapeRight(cx,cz),cy,shapeForward(cx,cz),col);
    }

    private void ribbon(Surface g, int a, int b, int l, int r, int col) {
        roadStrip(g, a, b, l, r, 0, col);
    }

    private void ribbonRaised(Surface g, int a, int b, int l, int r, int col) {
        roadStrip(g, a, b, l, r, 2, col);
    }

    private void roadStrip(Surface g, int a, int b, int l, int r, int raised, int col) {
        int ay = altitude(a) - eyeY - raised, by = altitude(b) - eyeY - raised;
        g.quad(viewRight(a,l),ay,viewForward(a,l), viewRight(a,r),ay,viewForward(a,r),
               viewRight(b,r),by,viewForward(b,r), viewRight(b,l),by,viewForward(b,l),col);
    }

    private void tree(Surface g, int s, int offset, int h) {
        orientShape(s, offset);
        int x = shapeX, y = altitude(s)-eyeY, z = shapeZ;
        int w = h / 4;
        poly4(g,x-11,y,z-7, x+11,y,z-7, x+11,y-h/3,z-7, x-11,y-h/3,z-7, 0x362137);
        poly3(g,x-w,y-35,z, x,y-h,z+w/5, x+w,y-35,z, 0x26434d);
        poly3(g,x,y-42,z-w/3, x,y-h,z+w/5, x+w,y-35,z, 0x35606a);
        poly3(g,x-w*3/4,y-h/3,z, x,y-h,z+w/5, x+w*3/4,y-h/3,z, 0x355664);
        poly3(g,x-w/3,y-h*2/3,z+1, x,y-h,z+w/5, x+w/3,y-h*2/3,z+1, 0x6d7484);
    }

    private void pillar(Surface g, int s, int offset, int size) {
        orientShape(s, offset);
        int x = shapeX, y = altitude(s)-eyeY, z = shapeZ;
        poly4(g,x-size,y,z, x+size,y,z, x+size,y-61,z, x-size,y-61,z, 0x786680);
        poly4(g,x-size-5,y-26,z-1, x+size+5,y-26,z-1,
               x+size+5,y-36,z-1, x-size-5,y-36,z-1, 0xeba4cc);
    }

    private void bendSign(Surface g, int s, int direction) {
        int offset = -direction*(ROAD+174);
        orientShape(s,offset);
        int x = shapeX, y = altitude(s)-eyeY, z = shapeZ;
        poly4(g,x-9,y,z,x+9,y,z,x+9,y-147,z,x-9,y-147,z,0x756b80);
        poly4(g,x-84,y-99,z,x+84,y-99,z,x+84,y-188,z,x-84,y-188,z,0xfdd1a4);
        poly4(g,x-78,y-106,z-1,x+78,y-106,z-1,x+78,y-181,z-1,x-78,y-181,z-1,0x4d3855);
        for (int i=-1; i<=1; i++) {
            int ax=x+i*47, b=direction*12;
            poly4(g,ax-b,y-116,z-2, ax+b,y-144,z-2, ax+2*b,y-144,z-2, ax,y-116,z-2,0xffbe82);
            poly4(g,ax-b,y-172,z-2, ax+b,y-144,z-2, ax+2*b,y-144,z-2, ax,y-172,z-2,0xffbe82);
        }
    }

    private void rock(Surface g, int s, int offset, int w) {
        orientShape(s,offset);
        int x = shapeX, y = altitude(s)-eyeY, z = shapeZ;
        poly4(g,x-w,y,z-w/3, x+w/3,y,z-w/2, x+w/4,y-w*2/3,z, x-w/3,y-w*3/4,z+w/5,0x41415f);
        poly4(g,x+w/3,y,z-w/2, x+w,y,z+w/3, x+w/4,y-w*2/3,z, x+w/4,y-w*2/3,z,0x4e4d68);
        poly3(g,x-w/3,y-w*3/4,z+w/5, x+w/4,y-w*2/3,z, x+w,y,z+w/3,0x66607b);
    }

    private void arch(Surface g, int s) {
        orientShape(s, 0);
        int x = shapeX, y = altitude(s)-eyeY, z = shapeZ;
        int w = ROAD + 44;
        poly4(g,x-w-15,y,z, x-w+15,y,z, x-w+15,y-495,z, x-w-15,y-495,z, 0x7c748b);
        poly4(g,x+w-15,y,z, x+w+15,y,z, x+w+15,y-495,z, x+w-15,y-495,z, 0x7c748b);
        poly4(g,x-w-15,y-433,z, x+w+15,y-433,z, x+w+15,y-495,z, x-w-15,y-495,z, 0x2b2940);
        poly4(g,x-w-8,y-477,z-2, x+w+8,y-477,z-2, x+w+8,y-468,z-2, x-w-8,y-468,z-2, ICE);
        for (int i = -3; i <= 3; i++) {
            int k = x + i * 75;
            poly4(g,k-13,y-457,z-2, k+13,y-457,z-2, k+13,y-444,z-2, k-13,y-444,z-2, WHITE);
        }
    }

    private void car(Surface g, int s, int carSide, int col, int turn, boolean glowing) {
        orientShape(s, carSide);
        int x = shapeX, y = altitude(s)-eyeY, z = shapeZ;
        int nose = turn * 2, stern = -turn;
        int lx = x - 51 + stern, rx = x + 51 + stern;
        int l2 = x - 42 + nose, r2 = x + 42 + nose;
        int rear = z-65, front = z+68;
        int shade = (col & 0xfefefe) >>> 1;
        int gloss = col + ((0xfefefe - (col & 0xfefefe)) >>> 2 & 0x3f3f3f);
        // Shadow and rubber tread of the wide rear tires.
        poly4(g,lx-10,y-1,rear-10, rx+10,y-1,rear-10, r2+10,y-1,front+6, l2-10,y-1,front+6, 0x292a42);
        poly4(g,lx-3,y,rear+9, lx+17,y,rear+9, lx+17,y-23,rear+9, lx-3,y-23,rear+9, 0x191727);
        poly4(g,rx-17,y,rear+9, rx+3,y,rear+9, rx+3,y-23,rear+9, rx-17,y-23,rear+9, 0x191727);
        // Sloping nacelle, left and right panels, and the angled nose cap.
        poly4(g,lx,y-12,rear, rx,y-12,rear, rx,y-38,rear+8, lx,y-38,rear+8, shade);
        poly4(g,lx,y-12,rear, lx,y-38,rear+8, l2,y-25,front, l2,y-10,front, shade);
        poly4(g,rx,y-12,rear, rx,y-38,rear+8, r2,y-25,front, r2,y-10,front, shade);
        poly4(g,lx,y-38,rear+8, rx,y-38,rear+8, r2,y-25,front, l2,y-25,front, col);
        poly4(g,l2,y-10,front, r2,y-10,front, r2,y-25,front, l2,y-25,front, shade);
        // Single-seat glass canopy and a light roof edge.
        poly4(g,x-29,y-35,z-38, x+29,y-35,z-38, x+20+turn,y-58,z-18, x-20+turn,y-58,z-18, 0x263254);
        poly4(g,x-20+turn,y-58,z-18, x+20+turn,y-58,z-18, x+16+nose,y-57,z+22, x-16+nose,y-57,z+22, 0x8aabd1);
        poly4(g,x-29,y-35,z-38, x-20+turn,y-58,z-18, x-16+nose,y-57,z+22, x-26+nose,y-28,z+46, 0x314363);
        poly4(g,x+29,y-35,z-38, x+20+turn,y-58,z-18, x+16+nose,y-57,z+22, x+26+nose,y-28,z+46, 0x33496a);
        poly4(g,x-16+nose,y-57,z+22, x+16+nose,y-57,z+22,
               x+26+nose,y-28,z+46, x-26+nose,y-28,z+46, 0x486582);
        // Rear spoiler and twin tail lights.
        poly4(g,lx-4,y-51,rear+4, rx+4,y-51,rear+4,
               rx+4,y-49,rear+22, lx-4,y-49,rear+22, gloss);
        poly4(g,lx+6,y-22,rear, lx+24,y-22,rear, lx+24,y-28,rear+1, lx+6,y-28,rear+1, 0xff7a9b);
        poly4(g,rx-24,y-22,rear, rx-6,y-22,rear, rx-6,y-28,rear+1, rx-24,y-28,rear+1, 0xff7a9b);
        if (glowing) {
            poly3(g,x-21,y-20,rear-1, x-9,y-20,rear-1, x-15,y-24,rear-45-(clock&7)*3, ICE);
            poly3(g,x+9,y-20,rear-1, x+21,y-20,rear-1, x+15,y-24,rear-45-(clock&7)*3, ICE);
        }
    }

    private void drawHud(Surface g) {
        g.rect(0,0,240,34,INK);
        g.rect(0,33,240,1,0x65495e);
        g.text("LAP",9,6,1,0xd4bfd4);
        digits(g,min(LAPS, progress / COURSE + 1),1,9,16,2,WHITE);
        g.text("/3",22,19,1,0xd4bfd4);
        g.text("CLOCK",69,6,1,0xd4bfd4);
        drawTime(g,clock,69,16,2,WHITE);
        g.text("RANK",173,6,1,0xd4bfd4);
        g.text(RANK[result == 0 ? standing() : result],173,16,2,ICE);
        g.rect(0,279,240,41,INK);
        g.rect(0,279,240,1,0x65495e);
        speedDial(g);
        g.text("BOOST",106,287,1,ICE);
        g.rect(105,299,85,8,0x32324e);
        g.rect(106,300,cells*83/100,6,boost > 0 ? WHITE : 0x60c9da);
        g.rect(106+35*83/100,299,1,8,0xc1c5d7);
        for (int i = 0; i < 3; i++) {
            int c = CAR_COLORS[i + 1];
            g.rect(196,284+i*10,3,5,c);
            g.text(CAR_NAMES[i+1],202,283+i*10,1,0xd4bfd4);
        }
        miniMap(g);
        if (phase == TITLE) {
            panel(g, 90, 106);
            g.text("VIOLET",65,102,3,WHITE);
            g.text("PASS",84,126,3,ICE);
            g.text("THREE-LAP ALPINE SPRINT",51,155,1,0xd4bfd4);
            g.text("FIRE TO START",81,175,1,0xffc49f);
            g.text("LEFT / RIGHT TO STEER",57,248,1,WHITE);
            g.text("UP GAS   DOWN BRAKE   FIRE BOOST",24,262,1,WHITE);
        } else if (paused) {
            panel(g, 114, 63);
            g.text("PAUSED",66,127,3,WHITE);
            g.text("STAR TO RESUME",78,155,1,ICE);
        } else if (phase == COUNTDOWN) {
            g.rect(105,98,30,33,INK);
            digits(g,1+(countdown-1)/30,1,111,102,3,ICE);
        } else if (phase == FINISH) {
            panel(g, 92, 107);
            g.text("FINISH",66,104,3,ICE);
            g.text(RANK[result],26,140,2,WHITE);
            g.text("BEST LAP",87,140,1,0xd4bfd4);
            drawTime(g,best,87,153,2,WHITE);
            g.text("FIRE TO RACE AGAIN",65,177,1,0xffc49f);
        } else if (clock < 26) {
            g.text("GO",103,93,3,ICE);
        } else if (clock - lapStarted < 58 && lapStarted > 0) {
            g.rect(58,78,126,21,INK);
            g.text("LAP",64,84,1,ICE);
            drawTime(g,lastLap,90,84,1,WHITE);
        }
    }

    private static void panel(Surface g, int y, int h) {
        g.rect(13,y,214,h,INK);
        g.rect(13,y,214,1,ICE);
        g.rect(13,y+h-1,214,1,0x674a70);
    }

    private void miniMap(Surface g) {
        g.rect(194,40,41,54,INK);
        for (int i = 0; i < SEGMENTS; i+=3) {
            int q = (i+3)%SEGMENTS;
            g.line(mapX(PATH_X[i]),mapY(PATH_Z[i]),mapX(PATH_X[q]),mapY(PATH_Z[q]),0x9e8aaf);
        }
        for (int i=0; i<rival.length; i++) {
            int rx = mapX(onPath(PATH_X,rival[i])), ry = mapY(onPath(PATH_Z,rival[i]));
            g.rect(rx-1,ry-1,3,3,CAR_COLORS[i+1]);
        }
        int x = mapX(onPath(PATH_X,progress)), y = mapY(onPath(PATH_Z,progress));
        g.rect(x-1,y-1,3,3,ICE);
    }

    private static int mapX(int x) { return 214 + x/280; }
    private static int mapY(int z) { return 67 - z/230; }

    private void speedDial(Surface g) {
        digits(g,min(999,speed*3),3,7,286,2,WHITE);
        g.text("KMH",47,293,1,0xd4bfd4);
        g.rect(8,305,78,4,0x32324e);
        g.rect(8,305,min(78,speed*78/120),4,speed > 98 ? ICE : 0xbe81c7);
    }

    private static void drawTime(Surface g, int frames, int x, int y, int scale, int rgb) {
        int seconds = frames / 30;
        digits(g,min(99,seconds / 60),2,x,y,scale,rgb);
        g.rect(x+13*scale,y+2*scale,scale,scale,rgb);
        g.rect(x+13*scale,y+4*scale,scale,scale,rgb);
        digits(g,seconds % 60,2,x+16*scale,y,scale,rgb);
        g.rect(x+28*scale,y+6*scale,scale,scale,rgb);
        digits(g,(frames % 30) * 10 / 30,1,x+31*scale,y,scale,rgb);
    }

    private static void digits(Surface g, int num, int count, int x, int y, int scale, int rgb) {
        for (int i = count - 1; i >= 0; i--) {
            g.text(NUMBER[num % 10],x+i*scale*6,y,scale,rgb);
            num /= 10;
        }
    }

    private int standing() {
        int p = 1;
        for (int i=0; i<rival.length; i++) if (rival[i] > progress) p++;
        return p;
    }

    // Package-visible read-only diagnostics for deterministic gameplay tests.
    int distance() { return progress; }
    int velocity() { return speed; }
    int offset() { return side; }
    int elapsed() { return clock; }
    int energy() { return cells; }
    int result() { return result; }
    int bestLap() { return best; }
    boolean isPaused() { return paused; }

    private static int mod(int x, int by) { int i = x % by; return i < 0 ? i + by : i; }
    private static int abs(int i) { return i < 0 ? -i : i; }
    private static int min(int a, int b) { return a < b ? a : b; }
    private static int max(int a, int b) { return a > b ? a : b; }
    private static int clamp(int x, int lo, int hi) { return min(hi, max(lo, x)); }
}
