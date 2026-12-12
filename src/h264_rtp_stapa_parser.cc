/*
 *  Copyright (c) Facebook, Inc. and its affiliates.
 */

#include "h264_rtp_stapa_parser.h"

#include <stdio.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "h264_bitstream_parser_state.h"
#include "h264_common.h"
#include "h264_nal_unit_parser.h"
#include "rtc_common.h"

namespace h264nal {

// General note: this is based off rfc6184/
// You can find it on this page:
// https://tools.ietf.org/html/rfc6184#section-5.6

// Parse RTP STAP-A state from the supplied buffer. Unlike the other
// parsers, the buffer is not unpacked as a whole: the NALU sizes count the
// escaped bytes of each aggregated NAL unit, so each NAL unit is unpacked
// on its own.
std::unique_ptr<H264RtpStapAParser::RtpStapAState>
H264RtpStapAParser::ParseRtpStapA(
    const uint8_t* data, size_t length,
    struct H264BitstreamParserState* bitstream_parser_state) noexcept {
  BitBuffer bit_buffer(data, length);
  return ParseRtpStapA(&bit_buffer, bitstream_parser_state);
}

std::unique_ptr<H264RtpStapAParser::RtpStapAState>
H264RtpStapAParser::ParseRtpStapA(
    BitBuffer* bit_buffer,
    struct H264BitstreamParserState* bitstream_parser_state) noexcept {
  // H264 RTP STAP-A pseudo-NAL Unit.
  auto rtp_stapa = std::make_unique<RtpStapAState>();

  // first read the common header
  rtp_stapa->header = H264NalUnitHeaderParser::ParseNalUnitHeader(bit_buffer);
  if (rtp_stapa->header == nullptr) {
#ifdef FPRINT_ERRORS
    fprintf(stderr, "error: cannot ParseNalUnitHeader in rtp ap\n");
#endif  // FPRINT_ERRORS
    return nullptr;
  }

  while (bit_buffer->RemainingBitCount() > 0) {
    // NALU size
    uint32_t nalu_size;
    if (!bit_buffer->ReadBits(16, nalu_size)) {
      return nullptr;
    }
    // Validate nalu_size fits in remaining buffer. Widen before the
    // multiply, not after: nalu_size is 16 bits today so the product
    // cannot wrap, but that is a property of the ReadBits above rather
    // than of this check.
    if (static_cast<uint64_t>(nalu_size) * 8 >
        bit_buffer->RemainingBitCount()) {
      return nullptr;
    }
    rtp_stapa->nal_unit_sizes.push_back(nalu_size);

    // Each aggregation unit is parsed from its own buffer, and the main
    // buffer is moved past it: the NAL unit payload parsers do not read
    // whole NAL units (e.g. the slice data is not parsed), so the next
    // aggregation unit cannot start where the parser stopped.
    std::vector<uint8_t> nal_unit(nalu_size);
    if (!bit_buffer->ReadBytes(nalu_size, nal_unit.data())) {
      return nullptr;
    }
    std::vector<uint8_t> unpacked_nal_unit =
        UnescapeRbsp(nal_unit.data(), nal_unit.size());
    BitBuffer nal_unit_bit_buffer(unpacked_nal_unit.data(),
                                  unpacked_nal_unit.size());

    // NALU header
    rtp_stapa->nal_unit_headers.push_back(
        H264NalUnitHeaderParser::ParseNalUnitHeader(&nal_unit_bit_buffer));
    if (rtp_stapa->nal_unit_headers.back() == nullptr) {
#ifdef FPRINT_ERRORS
      fprintf(stderr, "error: cannot ParseNalUnitHeader in rtp ap\n");
#endif  // FPRINT_ERRORS
      return nullptr;
    }

    // NALU payload
    rtp_stapa->nal_unit_payloads.push_back(
        H264NalUnitPayloadParser::ParseNalUnitPayload(
            &nal_unit_bit_buffer, *(rtp_stapa->nal_unit_headers.back()),
            bitstream_parser_state));
    if (rtp_stapa->nal_unit_payloads.back() == nullptr) {
      return nullptr;
    }
  }
  return rtp_stapa;
}

#ifdef FDUMP_DEFINE
void H264RtpStapAParser::RtpStapAState::fdump(
    FILE* outfp, int indent_level, ParsingOptions parsing_options) const {
  fprintf(outfp, "rtp_stapa {");
  indent_level = indent_level_incr(indent_level);

  fdump_indent_level(outfp, indent_level);
  header->fdump(outfp, indent_level);

  for (unsigned int i = 0; i < nal_unit_sizes.size(); ++i) {
    fdump_indent_level(outfp, indent_level);
    fprintf(outfp, "nal_unit_size: %zu", nal_unit_sizes[i]);

    fdump_indent_level(outfp, indent_level);
    nal_unit_headers[i]->fdump(outfp, indent_level);

    fdump_indent_level(outfp, indent_level);
    nal_unit_payloads[i]->fdump(outfp, indent_level,
                                nal_unit_headers[i]->nal_unit_type,
                                parsing_options);
  }

  indent_level = indent_level_decr(indent_level);
  fdump_indent_level(outfp, indent_level);
  fprintf(outfp, "}");
}
#endif  // FDUMP_DEFINE

}  // namespace h264nal
