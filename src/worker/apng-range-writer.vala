namespace ImageKit {
    /** Stages an entire native APNG export range in one isolated worker traversal. */
    internal sealed class ApngRangeWriter : Object {
        /** Writes the bounded sequence transport, with one encoded still on disk at a time. */
        internal static void write (string source, string output, WorkerRequest request)
                                    throws Error {
            var settings = request.processing_options;
            var capability = settings.descriptor ();
            var hdr = request.options.source_hdr == 1;
            capability.validate_animation (settings, hdr);
            if (!capability.supports_animation () || request.options.sequence_frames < 2 ||
                request.options.sequence_frames > capability.sequence_image_limit () ||
                request.options.page < 0 || !(request.options.source_hdr in new int[] { 0, 1 }) ||
                request.options.sdr_presentation) {
                throw new ImageError.EXPORT ("Invalid APNG range export policy");
            }
            var resolved = capability.resolve (settings, hdr);
            var still = capability.sequence_still_settings (settings, resolved, false);
            var path = output + ".frame.png";
            var storage = File.new_for_path (output).create (FileCreateFlags.PRIVATE);
            var stream = new DataOutputStream (storage);
            var manifest = new Json.Object ();
            int64 total_bytes = 12;
            int64 total_pixels = 0;
            var completed = 0;
            Error? failure = null;
            try {
                // Do not retain graphs referencing earlier canvases in the operation cache.
                Vips.cache_set_max (0);
                var valid = ImageNative.visit_apng (source, request.options.page,
                    request.options.sequence_frames, (input, index, source_count, source_loops,
                                              source_hdr, duration_us) => {
                    try {
                        if (index != request.options.page + completed ||
                            source_hdr != hdr || source_count < index + 1 || source_loops < 0 ||
                            source_loops > 65535) {
                            throw new ImageError.EXPORT ("Inconsistent APNG frame selection");
                        }
                        if (completed == 0) {
                            manifest.set_int_member ("source-count", source_count);
                            manifest.set_int_member ("source-loops", source_loops);
                            manifest.set_boolean_member ("source-hdr", source_hdr);
                            stream.put_uint32 (capability.sequence_magic ());
                            stream.put_uint32 ((uint32) request.options.sequence_frames);
                            stream.put_uint32 ((uint32) source_loops);
                        }
                        int64 pixels = (int64) input.width () * input.height ();
                        total_pixels += pixels;
                        if (pixels > EncoderFormat.MAX_ANIMATION_PIXELS ||
                            total_pixels > capability.sequence_pixel_limit ()) {
                            throw new ImageError.MEMORY ("APNG source exceeds the pixel budget");
                        }
                        int numerator, denominator;
                        var numerator_status = input.get_int ("majoris-image-delay-numerator", out numerator);
                        var denominator_status = input.get_int ("majoris-image-delay-denominator", out denominator);
                        if (numerator_status != 0 || denominator_status != 0) {
                            throw new ImageError.CORRUPT ("Missing native APNG delay");
                        }
                        uint32 delay;
                        if (capability.uses_fraction_timing ()) {
                            uint32 top;
                            capability.sequence_fraction (duration_us, numerator, denominator,
                                out top, out delay);
                            stream.put_uint32 (top);
                            total_bytes += 4;
                        } else {
                            delay = capability.sequence_delay_record (duration_us, numerator, denominator);
                        }
                        var image = ImageProcessor.render_image (input, request.transform, 0);
                        foreach (var field in new string[] { "n-pages", "page-height", "delay",
                            "loop", "gif-delay", "gif-loop" }) {
                            image.remove (field);
                        }
                        if (capability.preserves_sequence_hdr (settings, hdr)) {
                            ExportEngine.write_automatic_hdr_stage (input, image, path, still, hdr);
                        } else {
                            ExportEngine.write (image, path, still, hdr);
                        }
                        var file = File.new_for_path (path);
                        var info = file.query_info ("standard::size,standard::type",
                            FileQueryInfoFlags.NOFOLLOW_SYMLINKS);
                        var size = info.get_size ();
                        if (info.get_file_type () != FileType.REGULAR || size < 8 ||
                            size > EncoderFormat.MAX_FRAME_BYTES ||
                            size > capability.sequence_byte_limit () - total_bytes - 8) {
                            throw new ImageError.MEMORY ("APNG staging exceeds the byte budget");
                        }
                        stream.put_uint32 ((uint32) delay);
                        stream.put_uint32 ((uint32) size);
                        var encoded = file.read ();
                        // GIO splices incrementally; no encoded frame-sized byte array is created.
                        if (stream.splice (encoded, OutputStreamSpliceFlags.CLOSE_SOURCE) != size) {
                            throw new ImageError.CORRUPT ("Incomplete staged APNG frame");
                        }
                        total_bytes += 8 + size;
                        completed++;
                        return true;
                    } catch (Error error) {
                        failure = error;
                        return false;
                    } finally {
                        FileUtils.unlink (path);
                    }
                });
                if (failure != null) {
                    throw (owned) failure;
                }
                if (!valid || completed != request.options.sequence_frames) {
                    throw new ImageError.CORRUPT ("Invalid or unsupported native APNG range");
                }
                stream.close ();
                manifest.set_int_member ("staged-count", completed);
                var node = new Json.Node (Json.NodeType.OBJECT);
                node.set_object (manifest);
                FileUtils.set_contents (output + ".json", Json.to_string (node, false));
            } finally {
                if (!stream.is_closed ()) {
                    try {
                        stream.close ();
                    } catch (Error error) {
                        debug ("Cannot close APNG range staging: %s", error.message);
                    }
                }
            }
        }
    }
}
