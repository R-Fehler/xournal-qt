// Touchpad scrolling with momentum for a Flickable (page grid, sidebar, tab overview): Qt Quick's Flickable stops
// dead when the fingers lift. Like the canvas (ViewController), the content keeps the speed of the last movement
// (qt/docs/features/scrolling.md; FlickableGlide.h).
//   flickable: the Flickable (GridView, ListView)
import XournalQt.Canvas

FlickableGlide {}
