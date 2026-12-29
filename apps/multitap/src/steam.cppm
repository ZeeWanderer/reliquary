export module multitap.steam;
import multitap.gamepad;

export namespace multitap
{
int runLivePad(pad::Worker mode, unsigned app);
// Stdout carries private, newline-delimited frames to our own window.
int run(bool demo, int guests, bool check, bool desktopDemo, bool autoGroup);
}
