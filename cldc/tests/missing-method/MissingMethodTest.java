// SPDX-License-Identifier: GPL-2.0-only
import javax.microedition.midlet.MIDlet;

interface Contract {
    void call();
}

class Target implements Contract {
    public void call() {}
    public static void shared() {}
}

class Child extends Target {
    void callSuper() {
        super.call();
    }
}

public class MissingMethodTest extends MIDlet {
    protected void startApp() {
        Target target = new Target();
        Contract contract = target;
        try {
            target.call();
            throw new Error("virtual call succeeded");
        } catch (Error e) {
            check(e);
        }
        try {
            Target.shared();
            throw new Error("static call succeeded");
        } catch (Error e) {
            check(e);
        }
        try {
            contract.call();
            throw new Error("interface call succeeded");
        } catch (Error e) {
            check(e);
        }
        try {
            new Child().callSuper();
            throw new Error("special call succeeded");
        } catch (Error e) {
            check(e);
        }
        System.out.println("missing-method passed");
        notifyDestroyed();
    }

    private static void check(Error e) {
        // CLDC reports linkage errors through java.lang.Error.
        if (!"java.lang.NoSuchMethodError".equals(e.getMessage()) &&
                !ErrorTag.MISSING.equals(e.getMessage())) {
            throw e;
        }
    }

    protected void pauseApp() {}
    protected void destroyApp(boolean unconditional) {}
}
