namespace ImageKit {
    /** Adapts GTK output state and textures to the shared presentation policy. */
    internal class PresentationOutput : Object {
        /** Reads the completed preferred color description without blocking GTK. */
        [CCode (cname = "image_output_feedback_get", cheader_filename = "output-feedback.h")]
        private extern static int preferred_output (Gtk.Widget view);

        /** Inspects output and compositor support for color-aware HDR presentation. */
        private static DisplayCapability output_capability (Gtk.Widget view) {
            var native = view.get_native ();
            var surface = native?.get_surface ();
            var renderer = native?.get_renderer ();
            if (!view.get_mapped () || surface == null || !surface.get_mapped () ||
                renderer == null || !renderer.is_realized ()) {
                return DisplayCapability.UNREALIZED;
            }
            var display = surface.get_display ();
            if (display.get_monitor_at_surface (surface) == null) {
                return DisplayCapability.UNKNOWN;
            }
            // The Cairo renderer presents Cairo image surfaces with SDR color.
            if (renderer is Gsk.CairoRenderer) {
                return DisplayCapability.SDR;
            }
            // Only the compositor preference is known; scanout is not verified.
            switch (preferred_output (view)) {
                case 2: return DisplayCapability.PREFERRED_PQ;
                case 1: return DisplayCapability.PREFERRED_SDR;
                case 3: return DisplayCapability.PREFERRED_LINEAR;
                case 4: return DisplayCapability.PREFERRED_HLG;
                case 5: return DisplayCapability.PREFERRED_P3;
                case 6: return DisplayCapability.PREFERRED_BT2020_SDR;
                default: return DisplayCapability.UNKNOWN;
            }
        }

        /** Reads output capability information without changing the current presentation. */
        internal static PresentationDecision inspect (Gtk.Widget view,
            PresentationPolicy policy, bool hdr) {
            return Presentation.choose (policy, hdr, output_capability (view));
        }

        /** Produces a diagnostic description for an externally owned texture. */
        [CCode (cname = "image_texture_external_description", cheader_filename = "image-texture.h")]
        private extern static unowned string external_description (Gdk.Texture texture,
            out bool sdr, out bool hdr);

        /** Describes an already constructed texture without taking ownership of its pixels. */
        internal static PresentationDecision external (Gdk.Texture texture, out bool hdr) {
            PresentationDecision decision = {};
            bool sdr;
            decision.diagnostic = external_description (texture, out sdr, out hdr);
            decision.status = sdr ? PresentationStatus.SDR : PresentationStatus.EXTERNAL_UNVERIFIED;
            return decision;
        }

        /** Prepares a document preview and its selected texture color state. */
        internal static async Gdk.Texture render_texture (ImageDocument document,
            PresentationDecision decision, Cancellable stop) throws Error {
            var pixels = yield document.render_preview (Presentation.worker_tone_map (decision.tone_map,
                decision.encoding), stop);
            return yield presentation_texture_for_encoding (pixels, decision.encoding, stop,
                document.tone_mapping ());
        }

        /** Describes a safe working-space fallback if color texture preparation failed. */
        internal static PresentationDecision failed (PresentationPolicy policy, bool hdr) {
            if (hdr) {
                return failed_hdr (policy);
            }
            var fallback = Presentation.choose (policy, false, DisplayCapability.UNKNOWN);
            fallback.diagnostic = "Wide-gamut texture preparation failed. Showing working-space SDR.";
            return fallback;
        }

        /** Describes a safe SDR fallback if HDR texture preparation failed. */
        internal static PresentationDecision failed_hdr (PresentationPolicy policy) {
            var fallback = Presentation.choose (policy, true, DisplayCapability.UNKNOWN);
            fallback.diagnostic = "Color texture preparation failed. Showing tone-mapped SDR.";
            return fallback;
        }
    }
}
