# Multitap

The reference object is a controller adapter. You can tell which ports are in use from across the desk. Up close, each mark on a key tells you what pressing it will change.

![Multitap with numbered guest sockets beside the friend directory and session keys below](controller.png)

## Case and lighting

- Use fine-grained charcoal plastic, soft corners and a single light above the face. The shell, key caps and socket collars share the same viewing angle. [Faceplate](../src/faceplate.h) projects a 9 px case wall and a 3 px key wall straight down. Both keep the width of the top face.
- Pick up the light on the top of a raised rim and the lower inside edge of a hole. Keep the underside of the socket collar dark. The six pin holes and the keyway make an empty socket legible without a glow.
- The three lilac strokes, italic wordmark and four colored marks are printed on the shell. Vents are cut into it. Draw these at the screen’s pixel density. Keep text and moving parts in the Qt scene, separate from the [painted shell](../src/faceplate.cpp).
- The green smoked glass covers a single mint display. The meter, title, **DESKTOP**, counts and controller activity all use the same phosphor. Only their strokes feed the [soft light](../../../shared/desktop/LightSpill.qml). Keep the separator passive and the lettering sharp even when effects are unavailable.
- Keep the separate compatibility lens in its socket even when dark. Amber indicates limited functionality, red indicates that sessions are unavailable. A lit lens opens the report.

## Control surface

- The [display](../src/ConsoleDisplay.qml) reserves the right edge for counts and controller activity. Elide the title first. Count local controllers in the mix without giving them guest sockets.
- At 882 × 648, four [socket rows](../src/Port.qml) fit on the left. The collar keeps its diameter and position as a guest joins. A clock marks a pending invitation or input change. A colored device key reflects a confirmed permission. Keep names, status and controls in separate bounds even with tall fallback fonts.
- Keep both lists clipped inside their lips. More guests scroll within the bank. Search, filter and scroll position in the [friend directory](../src/Directory.qml) stay put.
- The gear opens one [Settings window](../src/SettingsWindow.qml) with the same shell. Put setup, defaults and diagnostics there. Keep the live mode and per-guest controls on the main console.
- The red power key opens a confirmation. It goes dark when there is nothing to end. Keep Steam panel and Guest link on labeled keys beside the round ones. They are harder to identify by silhouette alone.

## Key travel

The [cap](../src/KeyCap.qml) projects over the far edge of a fixed opening. Each round key sits in a 4 px recess. The capsules use the same end radius and a 3 px recess with a softer lower reflection along the straight edge.

At rest the cap exposes 3 px of its near wall. A press moves the face and its markings down 2 px, leaving 1 px of wall. Keep the opening, focus ring and hit area stationary. The top of a pressed cap still covers the far lip.

The [mode selector](../src/PadMode.qml) latches deeper. Its far edge reveals a dark inner wall while the near lip hides the lower bevel. Pressing a selected key uses its remaining travel inside that opening. Keep the lamp and legend together. Compare resting, held and released frames at native and fractional scale.
