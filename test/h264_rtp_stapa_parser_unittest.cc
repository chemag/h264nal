/*
 *  Copyright (c) Facebook, Inc. and its affiliates.
 */

#include "h264_rtp_stapa_parser.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "h264_common.h"
#include "rtc_common.h"

namespace h264nal {

class H264RtpStapAParserTest : public ::testing::Test {
 public:
  H264RtpStapAParserTest() {}
  ~H264RtpStapAParserTest() override {}
};

TEST_F(H264RtpStapAParserTest, TestSampleAUD) {
  // STAP-A (Aggregation Packet) containing PPS, SPS
  // fuzzer::conv: data
  const uint8_t buffer[] = {
      // STAP-A header
      0x78,
      // NALU 1 size
      0x00, 0x18,
      // NALU 1 (SPS)
      0x67, 0x42, 0xc0, 0x16, 0xa6, 0x11, 0x05, 0x07,
      0xe9, 0xb2, 0x00, 0x00, 0x03, 0x00, 0x02, 0x00,
      0x00, 0x03, 0x00, 0x64, 0x1e, 0x2c, 0x5c, 0x23,
      // NALU 2 size
      0x00, 0x06,
      // NALU 2 (PPS)
      0x68, 0xc8, 0x42, 0x02, 0x32, 0xc8
  };
  // fuzzer::conv: begin
  H264BitstreamParserState bitstream_parser_state;
  auto rtp_stapa = H264RtpStapAParser::ParseRtpStapA(buffer, arraysize(buffer),
                                                     &bitstream_parser_state);
  // fuzzer::conv: end

  EXPECT_TRUE(rtp_stapa != nullptr);

  // check the common header
  auto& header = rtp_stapa->header;
  EXPECT_EQ(0, header->forbidden_zero_bit);
  EXPECT_EQ(3, header->nal_ref_idc);
  EXPECT_EQ(NalUnitType::RTP_STAPA_NUT, header->nal_unit_type);

  // check there are 2 valid NAL units
  EXPECT_EQ(2, rtp_stapa->nal_unit_sizes.size());
  EXPECT_EQ(2, rtp_stapa->nal_unit_headers.size());
  EXPECT_EQ(2, rtp_stapa->nal_unit_payloads.size());

  // check the types
  EXPECT_EQ(NalUnitType::SPS_NUT,
            rtp_stapa->nal_unit_headers[0]->nal_unit_type);
  EXPECT_EQ(NalUnitType::PPS_NUT,
            rtp_stapa->nal_unit_headers[1]->nal_unit_type);

  // check the parser state
}

TEST_F(H264RtpStapAParserTest, TestSampleStapAWithSlice) {
  // STAP-A (Aggregation Packet) containing SPS, PPS, an IDR slice, and a
  // filler data NAL unit. The slice parser reads the slice header only,
  // and stops well before the end of the NAL unit: the filler data NAL
  // unit must still be found after it.
  // fuzzer::conv: data
  const uint8_t buffer[] = {
      // STAP-A header
      0x78,
      // NALU 1 size
      0x00, 0x18,
      // NALU 1 (SPS)
      0x67, 0x42, 0xc0, 0x16, 0xa6, 0x11, 0x05, 0x07,
      0xe9, 0xb2, 0x00, 0x00, 0x03, 0x00, 0x02, 0x00,
      0x00, 0x03, 0x00, 0x64, 0x1e, 0x2c, 0x5c, 0x23,
      // NALU 2 size
      0x00, 0x06,
      // NALU 2 (PPS)
      0x68, 0xc8, 0x42, 0x02, 0x32, 0xc8,
      // NALU 3 size
      0x00, 0x16,
      // NALU 3 (IDR slice)
      0x65, 0x88, 0x82, 0x06, 0x78, 0x8c, 0x50, 0x00,
      0x1c, 0xab, 0x8e, 0x00, 0x02, 0xfb, 0x31, 0xc0,
      0x00, 0x5f, 0x66, 0xfb, 0xef, 0xbe,
      // NALU 4 size
      0x00, 0x03,
      // NALU 4 (filler data)
      0x0c, 0xff, 0x80
  };
  // fuzzer::conv: begin
  H264BitstreamParserState bitstream_parser_state;
  auto rtp_stapa = H264RtpStapAParser::ParseRtpStapA(buffer, arraysize(buffer),
                                                     &bitstream_parser_state);
  // fuzzer::conv: end

  ASSERT_TRUE(rtp_stapa != nullptr);

  // check there are 4 valid NAL units
  ASSERT_EQ(4, rtp_stapa->nal_unit_sizes.size());
  ASSERT_EQ(4, rtp_stapa->nal_unit_headers.size());
  ASSERT_EQ(4, rtp_stapa->nal_unit_payloads.size());

  // check the sizes (the escaped ones, as in the packet)
  EXPECT_EQ(24, rtp_stapa->nal_unit_sizes[0]);
  EXPECT_EQ(6, rtp_stapa->nal_unit_sizes[1]);
  EXPECT_EQ(22, rtp_stapa->nal_unit_sizes[2]);
  EXPECT_EQ(3, rtp_stapa->nal_unit_sizes[3]);

  // check the types
  EXPECT_EQ(NalUnitType::SPS_NUT,
            rtp_stapa->nal_unit_headers[0]->nal_unit_type);
  EXPECT_EQ(NalUnitType::PPS_NUT,
            rtp_stapa->nal_unit_headers[1]->nal_unit_type);
  EXPECT_EQ(NalUnitType::CODED_SLICE_OF_IDR_PICTURE_NUT,
            rtp_stapa->nal_unit_headers[2]->nal_unit_type);
  EXPECT_EQ(NalUnitType::FILLER_DATA_NUT,
            rtp_stapa->nal_unit_headers[3]->nal_unit_type);

  // check some values
  auto& slice_header =
      rtp_stapa->nal_unit_payloads[2]->slice_layer_without_partitioning_rbsp
          ->slice_header;
  EXPECT_EQ(0, slice_header->first_mb_in_slice);
  EXPECT_EQ(7, slice_header->slice_type);
}

TEST_F(H264RtpStapAParserTest, TestSampleStapAZeroBytesBeforeSize) {
  // STAP-A (Aggregation Packet) containing SPS, PPS, an IDR slice that
  // ends with 2 zero bytes, and a filler data NAL unit. The 2 zero bytes
  // and the filler data NALU size ("00 03") that follows them look like
  // an emulation prevention sequence ("00 00 03") across the boundary
  // between the 2 aggregation units. It is not one: the NALU sizes are
  // not part of any NAL unit, and only the bytes of each NAL unit are
  // unescaped.
  // fuzzer::conv: data
  const uint8_t buffer[] = {
      // STAP-A header
      0x78,
      // NALU 1 size
      0x00, 0x18,
      // NALU 1 (SPS)
      0x67, 0x42, 0xc0, 0x16, 0xa6, 0x11, 0x05, 0x07,
      0xe9, 0xb2, 0x00, 0x00, 0x03, 0x00, 0x02, 0x00,
      0x00, 0x03, 0x00, 0x64, 0x1e, 0x2c, 0x5c, 0x23,
      // NALU 2 size
      0x00, 0x06,
      // NALU 2 (PPS)
      0x68, 0xc8, 0x42, 0x02, 0x32, 0xc8,
      // NALU 3 size
      0x00, 0x18,
      // NALU 3 (IDR slice, ending with 2 zero bytes)
      0x65, 0x88, 0x82, 0x06, 0x78, 0x8c, 0x50, 0x00,
      0x1c, 0xab, 0x8e, 0x00, 0x02, 0xfb, 0x31, 0xc0,
      0x00, 0x5f, 0x66, 0xfb, 0xef, 0xbe, 0x00, 0x00,
      // NALU 4 size
      0x00, 0x03,
      // NALU 4 (filler data)
      0x0c, 0xff, 0x80
  };
  // fuzzer::conv: begin
  H264BitstreamParserState bitstream_parser_state;
  auto rtp_stapa = H264RtpStapAParser::ParseRtpStapA(buffer, arraysize(buffer),
                                                     &bitstream_parser_state);
  // fuzzer::conv: end

  ASSERT_TRUE(rtp_stapa != nullptr);

  // check there are 4 valid NAL units
  ASSERT_EQ(4, rtp_stapa->nal_unit_sizes.size());
  ASSERT_EQ(4, rtp_stapa->nal_unit_headers.size());
  ASSERT_EQ(4, rtp_stapa->nal_unit_payloads.size());

  // check the sizes of the last 2 NAL units
  EXPECT_EQ(24, rtp_stapa->nal_unit_sizes[2]);
  EXPECT_EQ(3, rtp_stapa->nal_unit_sizes[3]);

  // check the types of the last 2 NAL units
  EXPECT_EQ(NalUnitType::CODED_SLICE_OF_IDR_PICTURE_NUT,
            rtp_stapa->nal_unit_headers[2]->nal_unit_type);
  EXPECT_EQ(NalUnitType::FILLER_DATA_NUT,
            rtp_stapa->nal_unit_headers[3]->nal_unit_type);
}

}  // namespace h264nal
