namespace ImageKit {
    /** A snapshot of available output color/HDR capabilities. */
    internal enum DisplayCapability {
        UNREALIZED, SDR, VERIFIED_HDR, UNKNOWN, PREFERRED_PQ, PREFERRED_SDR,
        PREFERRED_LINEAR, PREFERRED_HLG, PREFERRED_P3, PREFERRED_BT2020_SDR
    }

    /** Texture encodings shared with the native conversion adapter. */
    internal enum PresentationEncoding {
        WORKING = 0, PQ = 1, LINEAR = 2, HLG = 3, P3 = 4, BT2020_SDR = 5, HLG_SDR = 6,
        P3_TONE_MAPPED = 7, BT2020_TONE_MAPPED = 8, HLG_TONE_MAPPED = 9, SRGB_TONE_MAPPED = 10
    }

    /** One decision for base images, animation frames and tiles. */
    internal struct PresentationDecision {
        public PresentationStatus status;
        public bool tone_map;
        public bool hdr_texture;
        public PresentationEncoding encoding;

        /** Determines whether the same prepared texture can be reused. */
        public bool same_pixels (PresentationDecision other) {
            return tone_map == other.tone_map && encoding == other.encoding;
        }
        public unowned string diagnostic;
    }

    /** Chooses an output color state and constructs presentation-ready textures. */
    internal class Presentation : Object {
#if !PRESENTATION_POLICY_ONLY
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
            return choose (policy, hdr, output_capability (view));
        }
#endif

        /** Requests worker tone mapping only when the selected texture conversion does not do it. */
        internal static bool worker_tone_map (bool tone_map, PresentationEncoding encoding) {
            return tone_map && encoding != PresentationEncoding.P3_TONE_MAPPED &&
                encoding != PresentationEncoding.BT2020_TONE_MAPPED &&
                encoding != PresentationEncoding.HLG_TONE_MAPPED;
        }

        /** Selects the requested output color policy subject to detected capability. */
        internal static PresentationDecision choose (PresentationPolicy policy, bool hdr,
            DisplayCapability output) {
            PresentationDecision result = {};
            if (!hdr) {
                result.status = PresentationStatus.SDR;
                result.diagnostic = "SDR source.";
                switch (output) {
                    case DisplayCapability.PREFERRED_P3:
                        result.encoding = PresentationEncoding.P3;
                        result.diagnostic = "SDR source in Display P3; compositor output is unverified.";
                        break;
                    case DisplayCapability.PREFERRED_BT2020_SDR:
                    case DisplayCapability.PREFERRED_PQ:
                    case DisplayCapability.PREFERRED_LINEAR:
                    case DisplayCapability.VERIFIED_HDR:
                        result.encoding = PresentationEncoding.BT2020_SDR;
                        result.diagnostic = "SDR source in linear BT.2020; reference white preserved.";
                        break;
                    case DisplayCapability.PREFERRED_HLG:
                        result.encoding = PresentationEncoding.HLG_SDR;
                        result.diagnostic = "SDR source in reference-white HLG transport; output is unverified.";
                        break;
                    default:
                        break;
                }
            } else if (policy != PresentationPolicy.SDR &&
                       output == DisplayCapability.VERIFIED_HDR) {
                result.status = PresentationStatus.NATIVE_HDR;
                result.hdr_texture = true;
                result.encoding = PresentationEncoding.PQ;
                result.diagnostic = "Native HDR presentation verified.";
            } else if (policy != PresentationPolicy.SDR && (output == DisplayCapability.PREFERRED_PQ ||
                       output == DisplayCapability.PREFERRED_LINEAR || output == DisplayCapability.PREFERRED_HLG)) {
                result.status = PresentationStatus.HDR_SUBMITTED;
                result.hdr_texture = true;
                switch (output) {
                    case DisplayCapability.PREFERRED_LINEAR:
                        result.encoding = PresentationEncoding.LINEAR;
                        result.diagnostic = "Linear Rec.2100 submitted to GTK; physical HDR output is unverified.";
                        break;
                    case DisplayCapability.PREFERRED_HLG:
                        result.encoding = PresentationEncoding.HLG;
                        result.diagnostic = "Rec.2100 HLG submitted to GTK; physical HDR output is unverified.";
                        break;
                    default:
                        result.encoding = PresentationEncoding.PQ;
                        result.diagnostic = "Rec.2100 PQ submitted to GTK; physical HDR output is unverified.";
                        break;
                }
            } else {
                result.tone_map = true;
                result.status = policy == PresentationPolicy.HDR_PREFERRED ?
                    PresentationStatus.HDR_UNAVAILABLE : PresentationStatus.SDR_TONE_MAPPED;
                // Map original HDR pixels directly into the negotiated SDR gamut.
                switch (output) {
                    case DisplayCapability.PREFERRED_P3:
                        result.encoding = PresentationEncoding.P3_TONE_MAPPED;
                        break;
                    case DisplayCapability.PREFERRED_BT2020_SDR:
                    case DisplayCapability.PREFERRED_PQ:
                    case DisplayCapability.PREFERRED_LINEAR:
                    case DisplayCapability.VERIFIED_HDR:
                        result.encoding = PresentationEncoding.BT2020_TONE_MAPPED;
                        break;
                    case DisplayCapability.PREFERRED_HLG:
                        result.encoding = PresentationEncoding.HLG_TONE_MAPPED;
                        break;
                    default:
                        break;
                }
                if (policy == PresentationPolicy.SDR) {
                    result.diagnostic = "SDR policy: color-managed tone mapping.";
                } else if (output == DisplayCapability.UNREALIZED) {
                    result.diagnostic = "No realized output surface. Showing tone-mapped SDR.";
                } else if (output == DisplayCapability.SDR) {
                    result.diagnostic = "SDR renderer. Showing tone-mapped SDR.";
                } else if (output == DisplayCapability.PREFERRED_SDR || output == DisplayCapability.PREFERRED_P3 ||
                           output == DisplayCapability.PREFERRED_BT2020_SDR) {
                    result.diagnostic = "Compositor prefers SDR. Showing tone-mapped SDR.";
                } else {
                    result.diagnostic = "GDK cannot verify HDR output for this surface. Showing tone-mapped SDR.";
                }
            }
            return result;
        }

#if !PRESENTATION_POLICY_ONLY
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
            var pixels = yield document.render_preview (worker_tone_map (decision.tone_map,
                decision.encoding), stop);
            return yield presentation_texture_for_encoding (pixels, decision.encoding, stop,
                document.tone_mode);
        }

        /** Renders an original media frame through the same presentation policy as a document. */
        internal static async Gdk.Texture render_media_texture (MediaFrame? frame, MediaFrameSource? source,
            int edge, PresentationDecision decision, Cancellable stop) throws Error {
            var decoder = new DecoderRegistry ();
            var recipe = new RenderOptions ();
            MediaFrame preview;
            var tone_map = worker_tone_map (decision.tone_map, decision.encoding);
            if (frame != null) {
                preview = yield decoder.render_media_frame (frame, recipe, edge, tone_map, stop);
            } else {
                assert (source != null);
                preview = yield decoder.render_media_source (source, recipe, edge, tone_map, stop);
            }
            return yield presentation_texture_for_encoding (preview.pixels, decision.encoding, stop);
        }

        /** Describes a safe working-space fallback if color texture preparation failed. */
        internal static PresentationDecision failed (PresentationPolicy policy, bool hdr) {
            if (hdr) {
                return failed_hdr (policy);
            }
            var fallback = choose (policy, false, DisplayCapability.UNKNOWN);
            fallback.diagnostic = "Wide-gamut texture preparation failed. Showing working-space SDR.";
            return fallback;
        }

        /** Describes a safe SDR fallback if HDR texture preparation failed. */
        internal static PresentationDecision failed_hdr (PresentationPolicy policy) {
            var fallback = choose (policy, true, DisplayCapability.UNKNOWN);
            fallback.diagnostic = "Color texture preparation failed. Showing tone-mapped SDR.";
            return fallback;
        }
#endif
    }
}
