import javax.microedition.lcdui.Canvas;
import javax.microedition.lcdui.Command;
import javax.microedition.lcdui.CommandListener;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Displayable;
import javax.microedition.lcdui.Font;
import javax.microedition.lcdui.Form;
import javax.microedition.lcdui.Graphics;
import javax.microedition.lcdui.Image;
import javax.microedition.lcdui.StringItem;
import javax.microedition.midlet.MIDlet;

/** Runtime font probe. Logs measurements separately from visual judgement. */
public final class FontTestMIDlet extends MIDlet implements CommandListener {
    private Display display;
    private ProbeCanvas canvas;
    private Form form;
    private int failures;
    private final Command formCommand = new Command("\u65e5\u672c\u8a9eForm", Command.SCREEN, 1);
    private final Command canvasCommand = new Command("\u753b\u9762Canvas", Command.SCREEN, 1);
    private final Command exitCommand = new Command("Exit", Command.EXIT, 1);

    protected void startApp() {
        if (display == null) {
            display = Display.getDisplay(this);
            canvas = new ProbeCanvas();
            form = makeForm();
        }
        display.setCurrent(canvas);
        System.out.println("[FONTTEST] start");
        finishChecks();
    }
    protected void pauseApp() { System.out.println("[FONTTEST] pause"); }
    protected void destroyApp(boolean unconditional) {
        System.out.println("[FONTTEST] destroy unconditional=" + unconditional);
    }
    public void commandAction(Command c, Displayable d) {
        if (c == exitCommand) notifyDestroyed();
        else if (c == formCommand) display.setCurrent(form);
        else if (c == canvasCommand) display.setCurrent(canvas);
    }
    private Form makeForm() {
        Form f = new Form("\u65e5\u672c\u8a9e\u30d5\u30a9\u30f3\u30c8\u8a3a\u65ad");
        f.append(new StringItem("\u672c\u6587", "\u65e5\u672c\u8a9e\u8868\u793a \u6f22\u5b57\u304b\u306a\u30ab\u30ca"));
        f.append(new StringItem("\u534a\u89d2", "\uFF76\uFF80\uFF76\uFF85 \uFF9E\uFF9F"));
        f.append(new StringItem("\u6ce8\u8a18", "ABC 123 \u53e5\u8aad\u70b9\u3002\u3001\uFF01\uFF1F"));
        f.addCommand(canvasCommand); f.addCommand(exitCommand); f.setCommandListener(this);
        return f;
    }

    private final class ProbeCanvas extends Canvas {
        private Image sampleImage;
        private int sampleWidth;
        private int sampleHeight;

        ProbeCanvas() {
            addCommand(formCommand); addCommand(exitCommand); setCommandListener(FontTestMIDlet.this);
            logFonts();
        }
        private void logFonts() {
            Font[] fonts = new Font[] {
                Font.getFont(Font.FACE_SYSTEM, Font.STYLE_PLAIN, Font.SIZE_SMALL),
                Font.getFont(Font.FACE_SYSTEM, Font.STYLE_PLAIN, Font.SIZE_MEDIUM),
                Font.getFont(Font.FACE_SYSTEM, Font.STYLE_PLAIN, Font.SIZE_LARGE) };
            int i;
            check(fonts[0].getSize() == Font.SIZE_SMALL, "smallEnum");
            check(fonts[1].getSize() == Font.SIZE_MEDIUM, "mediumEnum");
            check(fonts[2].getSize() == Font.SIZE_LARGE, "largeEnum");
            Font defaultFont = Font.getDefaultFont();
            check(defaultFont.getHeight() == fonts[1].getHeight(), "defaultHeightMedium");
            check(defaultFont.getSize() == fonts[1].getSize(), "defaultSizeMedium");
            System.out.println("[FONTTEST] defaultSize=" + defaultFont.getSize() +
                               " defaultHeight=" + defaultFont.getHeight());
            for (i = 0; i < fonts.length; i++) {
                int style = i == 0 ? Font.STYLE_PLAIN : (i == 1 ? Font.STYLE_BOLD :
                    Font.STYLE_ITALIC | Font.STYLE_UNDERLINED);
                logOne(i, Font.getFont(Font.FACE_SYSTEM, style, fonts[i].getSize()), style);
            }
            classify(fonts); logWidths(fonts[1]);
        }
        private void logOne(int slot, Font f, int style) {
            String sample = "\u65e5\u672c\u8a9eA\u30ab\u30ca";
            System.out.println("[FONTTEST] slot=" + slot + " size=" + f.getSize() +
                " height=" + f.getHeight() + " baseline=" + f.getBaselinePosition() +
                " style=" + style + " charWidth日=" + f.charWidth('\u65e5') +
                " charWidthA=" + f.charWidth('A') + " charWidth半角=" + f.charWidth('\uFF76') +
                " actualStyle=" + f.getStyle() + " stringWidth=" + f.stringWidth(sample));
            check(f.getBaselinePosition() > 0 && f.getBaselinePosition() <= f.getHeight(),
                  "baseline" + slot);
        }
        private void classify(Font[] fonts) {
            int a = fonts[0].getHeight(), b = fonts[1].getHeight(), c = fonts[2].getHeight();
            String tuple = a + "/" + b + "/" + c, profile = "unknown";
            if (a == 11 && b == 12 && c == 14) profile = "compact";
            else if (a == 12 && b == 14 && c == 16) profile = "standard";
            else if (a == 12 && b == 16 && c == 24) profile = "roomy";
            else if (a == b && b == c) profile = "legacy";
            System.out.println("[FONTTEST] heightTuple=" + tuple + " profile=" + profile);
            check(!profile.equals("unknown"), "heightTuple");
            if (profile.equals("legacy")) System.out.println("[FONTTEST] legacySameHeight=true");
        }
        private void logWidths(Font f) {
            String[] samples = new String[] {
                "\u65e5\u672c\u8a9e\u8868\u793a", "\u6f22\u5b57\u304b\u306a\u30ab\u30ca",
                "\u6fc1\u70b9\u534a\u6fc1\u70b9\uFF9E\uFF9F\u30FC",
                "\u53e5\u8aad\u70b9\u3002\u3001\uFF01\uFF1F", "ABCabc 0123 !?",
                "\uFF76\uFF80\uFF76\uFF85 \uFF71\uFF72\uFF73", "  \u7A7A\u767D" };
            int i;
            for (i = 0; i < samples.length; i++) {
                String s = samples[i]; int sum = 0, j;
                for (j = 0; j < s.length(); j++) sum += f.charWidth(s.charAt(j));
                check(f.stringWidth(s) == sum, "widthCase" + i);
                System.out.println("[FONTTEST] widthCase=" + i + " chars=" + s.length() +
                    " string=" + f.stringWidth(s) + " charSum=" + sum +
                    " equal=" + (f.stringWidth(s) == sum));
            }
            check(f.stringWidth("") == 0, "emptyWidth");
        }
        private void check(boolean ok, String name) {
            if (!ok) { failures++; System.out.println("[FONTTEST] FAIL=" + name); }
            else System.out.println("[FONTTEST] PASS=" + name);
        }
        protected void paint(Graphics g) {
            int w = getWidth(), h = getHeight();
            if (sampleImage == null || sampleWidth != w || sampleHeight != h) {
                sampleImage = Image.createImage(w, h);
                sampleWidth = w;
                sampleHeight = h;
            }
            Image image = sampleImage;
            Graphics ig = image.getGraphics();
            ig.setColor(0x102030); ig.fillRect(0, 0, w, h);
            ig.translate(1, 1); ig.setClip(0, 0, w - 2, h - 2);
            String[] text = new String[] { "\u65e5\u672c\u8a9e\u8868\u793a",
                "\u6f22\u5b57\u304b\u306a\u30ab\u30ca \uFF76\uFF80\uFF76\uFF85",
                "ABC 123 \u53e5\u8aad\u70b9\u3002\u3001\uFF01\uFF1F" };
            int[] sizes = new int[] { Font.SIZE_LARGE, Font.SIZE_MEDIUM, Font.SIZE_SMALL };
            int[] styles = new int[] { Font.STYLE_PLAIN, Font.STYLE_BOLD,
                                       Font.STYLE_ITALIC | Font.STYLE_UNDERLINED };
            int y = 2, i;
            for (i = 0; i < text.length; i++) {
                Font f = Font.getFont(Font.FACE_SYSTEM, styles[i], sizes[i]);
                ig.setFont(f); ig.setColor(0xffffff);
                ig.drawString(text[i], 2, y, Graphics.TOP | Graphics.LEFT);
                y += f.getHeight() + 2;
            }
            ig.setColor(0xffc040);
            Font baselineFont = Font.getFont(Font.FACE_SYSTEM, Font.STYLE_PLAIN, Font.SIZE_MEDIUM);
            int baselineY = y + baselineFont.getBaselinePosition();
            ig.drawLine(0, baselineY, w, baselineY);
            ig.setFont(baselineFont);
            ig.setColor(0x80ff80);
            ig.drawString("\u57fa\u6e96", 2, baselineY, Graphics.BASELINE | Graphics.LEFT);
            ig.drawString("clip", w - 2, h - 2, Graphics.BOTTOM | Graphics.RIGHT);
            ig.drawString("tofu \uE000", 2, h - 2, Graphics.BOTTOM | Graphics.LEFT);
            g.setClip(1, 1, w - 2, h - 2); g.drawImage(image, 0, 0, Graphics.TOP | Graphics.LEFT);
            g.setClip(0, 0, w, h);
        }
    }

    private void finishChecks() {
        if (failures == 0) System.out.println("[FONTTEST] ALLPASS measurementsOnly=true");
        else System.out.println("[FONTTEST] FAILURES=" + failures + " measurementsOnly=true");
    }
}
