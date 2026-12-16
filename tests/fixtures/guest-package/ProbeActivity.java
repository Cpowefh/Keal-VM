package keal.vm.scanprobe;

import android.app.Activity;
import android.content.res.Resources;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.os.Bundle;
import android.widget.ImageView;

/** No permissions, shared UID or native libraries. The standalone probe calls
 * render(), not onCreate(): it is intentionally not an Activity launch test. */
public final class ProbeActivity extends Activity {
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        ImageView image = new ImageView(this);
        image.setImageBitmap(render(getResources(), 0));
        setContentView(image);
    }

    public static Bitmap render(Resources res, int phase) {
        if (phase != 0 && phase != 1) throw new IllegalArgumentException("phase");
        if (!"Keal Canvas Probe".equals(res.getString(R.string.probe_title)))
            throw new IllegalStateException("wrong resources");
        Bitmap frame = Bitmap.createBitmap(480, 800, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(frame);
        Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        canvas.drawColor(res.getColor(R.color.background, null));
        paint.setColor(res.getColor(phase == 0 ? R.color.mint : R.color.sun, null));
        canvas.drawCircle(160 + 160 * phase, 400, 96, paint);
        canvas.drawRoundRect(64, 624, 240 + 176 * phase, 648, 12, 12, paint);
        return frame;
    }
}
