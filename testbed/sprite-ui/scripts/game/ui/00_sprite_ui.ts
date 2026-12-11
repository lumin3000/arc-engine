// Driver for testbed/sprite-ui: a grid of sprite-batch rectangles, one line of SDF text and one
// ImGui window, drawn every frame in screen space. Takes one screenshot and quits.
//   shot:     the picture of the expected image.
//   shot-alt: the rectangles in other colours, so the picture must differ.

const SHOT_FRAME = 30;
const TARGET_FRAMES = 45;

let startupFinished = false;
let frame = 0;
let finished = false;

StartupFlow.registerStartupSteps([
  function* () {
    yield;
    imgui.init();
    startupFinished = true;
    jtask.log(`[sprite-ui] startup finished (mode=${globalThis.__RUN_MODE__})`);
  },
]);

FrameStageCallbacks.register(
  function (_dt: number) {
    if (!startupFinished || finished) return;
    frame += 1;
    const mode = globalThis.__RUN_MODE__;
    if (mode !== "shot" && mode !== "shot-alt") {
      finished = true;
      jtask.log.error("[sprite-ui] FAIL unknown mode " + mode);
      app_quit(1);
      return;
    }
    const alt = mode === "shot-alt";

    coord.push_screen_space();
    let rects = 0;
    for (let row = 0; row < 6; row++) {
      for (let col = 0; col < 12; col++) {
        const x = 20 + col * 28, y = 150 + row * 28;
        const r = col / 11, g = row / 5;
        draw.rect(x, y, x + 24, y + 24, {
          z_layer: draw.ZLAYER_UI,
          col: alt ? [g, 0.3, r, 1.0] : [r, g, 0.6, 1.0],
        });
        rects += 1;
      }
    }
    draw.text(20, 110, "sprite-ui: sprites, text, imgui", {
      pivot: draw.PIVOT_TOP_LEFT,
      z_layer: draw.ZLAYER_UI,
      font_size: 22,
      col: [1.0, 0.9, 0.4, 1.0],
    });

    imgui.begin_frame();
    imgui.set_next_window_pos(380, 20);
    imgui.set_next_window_size(240, 110);
    if (imgui.begin("sprite-ui", 0)) {
      imgui.text("ImGui window");
      imgui.text("rectangles: " + rects);
    }
    imgui.end();
    imgui.end_frame();

    if (frame === SHOT_FRAME) render.screenshot(`shot_${mode}.png`);
    if (frame === TARGET_FRAMES) {
      finished = true;
      jtask.log(`[sprite-ui] PASS frames=${frame} rects=${rects}`);
      app_quit(0);
    }
  },
  FrameStagePriority.HUD,
  "SpriteUi.Frame",
);
