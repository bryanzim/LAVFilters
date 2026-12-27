// -----------------------------------------------------------------
// IMediaSideData interface and data structure definitions
// -----------------------------------------------------------------

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// -----------------------------------------------------------------
// Interface to exchange binary side data
// -----------------------------------------------------------------
// This interface should be implemented in IMediaSample objects and accessed through IUnknown
// It allows binary side data to be attached to the media samples and delivered with them
// Restrictions: Only one side data per type can be attached
interface __declspec(uuid("F940AE7F-48EB-4377-806C-8FC48CAB2292")) IMediaSideData : public IUnknown
{
    // Set the side data identified by guidType to the data provided
    // The provided data will be copied and stored internally
    STDMETHOD(SetSideData)(GUID guidType, const BYTE *pData, std::size_t size) PURE;

    // Get the side data identified by guidType
    // The caller receives pointers to the internal data, and the pointers shall stay
    // valid for the lifetime of the object
    STDMETHOD(GetSideData)(GUID guidType, const BYTE **pData, std::size_t *pSize) PURE;
};

// -----------------------------------------------------------------
// High-Dynamic-Range (HDR) Side Data
// -----------------------------------------------------------------

// {53820DBC-A7B8-49C4-B17B-E511591A790C}
DEFINE_GUID(IID_MediaSideDataHDR, 0x53820dbc, 0xa7b8, 0x49c4, 0xb1, 0x7b, 0xe5, 0x11, 0x59, 0x1a, 0x79, 0xc);

#pragma pack(push, 1)
struct MediaSideDataHDR
{
    // coordinates of the primaries, in G-B-R order
    std::array<double, 3U> display_primaries_x{};
    std::array<double, 3U> display_primaries_y{};
    // white point
    double white_point_x{ 0.0 };
    double white_point_y{ 0.0 };
    // luminance
    double max_display_mastering_luminance{ 0.0 };
    double min_display_mastering_luminance{ 0.0 };
};
#pragma pack(pop)

// {ED6AE576-7CBE-41A6-9DC3-07C35DC13EF9}
DEFINE_GUID(IID_MediaSideDataHDRContentLightLevel, 0xed6ae576, 0x7cbe, 0x41a6, 0x9d, 0xc3, 0x7, 0xc3, 0x5d, 0xc1, 0x3e,
            0xf9);

#pragma pack(push, 1)
struct MediaSideDataHDRContentLightLevel
{
    // maximum content light level (cd/m2)
    unsigned int MaxCLL{ 0U };

    // maximum frame average light level (cd/m2)
    unsigned int MaxFALL{ 0U };
};
#pragma pack(pop)

// old version without the two identification fields
// {183ED511-8910-4262-88F6-4946BC799C84}
#if defined(__clang__)
DEFINE_GUID(IID_MediaSideDataHDR10PlusOld, 0x183ed511, 0x8910, 0x4262, 0x88, 0xf6, 0x49, 0x46, 0xbc, 0x79, 0x9c, 0x84);
#else
DEFINE_GUID([[deprecated]] IID_MediaSideDataHDR10PlusOld, 0x183ed511, 0x8910, 0x4262, 0x88, 0xf6, 0x49, 0x46, 0xbc, 0x79, 0x9c, 0x84);
#endif

// {6FF47D98-3EF9-4335-A65E-E71880C15BD9}
DEFINE_GUID(IID_MediaSideDataHDR10Plus, 0x6ff47d98, 0x3ef9, 0x4335, 0xa6, 0x5e, 0xe7, 0x18, 0x80, 0xc1, 0x5b, 0xd9);

#pragma pack(push, 1)
// HDR10+ metadata according to SMPTE 2094-40
// Refer to the specification for the meaning of the fields
//
// All pixel values are kept as-is, rational values are normalized as double-precision floating point
struct MediaSideDataHDR10Plus
{
    // spec identification
    unsigned int itu_t_t35_country_code{ 0U };
    unsigned int application_version{ 0U };

    // number of windows (1-3)
    unsigned int num_windows{ 0U };

    // processing windows
    struct
    {
        unsigned int upper_left_corner_x{ 0U };
        unsigned int upper_left_corner_y{ 0U };
        unsigned int lower_right_corner_x{ 0U };
        unsigned int lower_right_corner_y{ 0U };
        unsigned int center_of_ellipse_x{ 0U };
        unsigned int center_of_ellipse_y{ 0U };
        unsigned int rotation_angle{ 0U };
        unsigned int semimajor_axis_internal_ellipse{ 0U };
        unsigned int semimajor_axis_external_ellipse{ 0U };
        unsigned int semiminor_axis_external_ellipse{ 0U };
        unsigned int overlap_process_option{ 0U };

        std::array<double, 3U> maxscl{};
        double average_maxrgb{ 0.0 };

        unsigned int num_distribution_maxrgb_percentiles{ 0U };
        struct
        {
            unsigned int percentage{ 0U };
            double percentile{ 0.0 };
        } distribution_maxrgb_percentiles[15U];

        double fraction_bright_pixels{ 0.0 };

        unsigned int tone_mapping_flag{ 0U };

        double knee_point_x{ 0.0 };
        double knee_point_y{ 0.0 };

        unsigned int num_bezier_curve_anchors{ 0U };
        std::array<double, 15U> bezier_curve_anchors{};

        unsigned int color_saturation_mapping_flag{ 0U };
        double color_saturation_weight{ 0.0 };
    } windows[3U];

    double targeted_system_display_maximum_luminance{ 0.0 };

    unsigned int targeted_system_display_actual_peak_luminance_flag{ 0U };
    unsigned int num_rows_targeted_system_display_actual_peak_luminance{ 0U };
    unsigned int num_cols_targeted_system_display_actual_peak_luminance{ 0U };
    std::array<std::array<double, 25U>, 25U> targeted_system_display_actual_peak_luminance{};

    unsigned int mastering_display_actual_peak_luminance_flag{ 0U };
    unsigned int num_rows_mastering_display_actual_peak_luminance{ 0U };
    unsigned int num_cols_mastering_display_actual_peak_luminance{ 0U };
    std::array<std::array<double, 25U>, 25U> mastering_display_actual_peak_luminance{};
};
#pragma pack(pop)

// {BAE40E6C-5B93-4170-90CC-5D5F02A29638}
DEFINE_GUID(IID_MediaSideDataDOVIRPU, 0xbae40e6c, 0x5b93, 0x4170, 0x90, 0xcc, 0x5d, 0x5f, 0x2, 0xa2, 0x96, 0x38);

// {277EE779-13F4-434E-BDEC-3D6F8C0E15D2}
#if defined(__clang__)
DEFINE_GUID(IID_MediaSideDataDOVIMetadata, 0x277ee779, 0x13f4, 0x434e, 0xbd, 0xec, 0x3d, 0x6f, 0x8c, 0xe, 0x15, 0xd2);
#else
DEFINE_GUID([[deprecated]] IID_MediaSideDataDOVIMetadata, 0x277ee779, 0x13f4, 0x434e, 0xbd, 0xec, 0x3d, 0x6f, 0x8c, 0xe, 0x15, 0xd2);
#endif

// {F1949F1C-7474-4F0F-B110-FB734C08851D}
DEFINE_GUID(IID_MediaSideDataDOVIMetadataV2, 0xf1949f1c, 0x7474, 0x4f0f, 0xb1, 0x10, 0xfb, 0x73, 0x4c, 0x8, 0x85, 0x1d);

#pragma pack(push, 1)
// Dolby Vision metadata
// Refer to the specification for the meaning of the fields
// Note: This structure may be extended towards the end if needed, do not rely on a fixed size, but rather a minimum size
// Version History
//  - Version 1, Header/Mapping/ColorMetadata
//  - Version 2, Extensions (ensure the V2 metadata GUID is used above for this to be valid)
struct MediaSideDataDOVIMetadata
{
    struct
    {
        std::uint8_t rpu_type{};
        std::uint16_t rpu_format{};
        std::uint8_t vdr_rpu_profile{};
        std::uint8_t vdr_rpu_level{};
        std::uint8_t chroma_resampling_explicit_filter_flag{};
        std::uint8_t coef_data_type; /* informative, lavc always converts to fixed */
        std::uint8_t coef_log2_denom{};
        std::uint8_t vdr_rpu_normalized_idc{};
        std::uint8_t bl_video_full_range_flag{};
        std::uint8_t bl_bit_depth;  /* [8, 16] */
        std::uint8_t el_bit_depth;  /* [8, 16] */
        std::uint8_t vdr_bit_depth; /* [8, 16] */
        std::uint8_t spatial_resampling_filter_flag{};
        std::uint8_t el_spatial_resampling_filter_flag{};
        std::uint8_t disable_residual_flag{};
    } Header;

    struct
    {
        std::uint8_t vdr_rpu_id{};
        std::uint8_t mapping_color_space{};
        std::uint8_t mapping_chroma_format_idc{};

        struct
        {
#define LAV_DOVI_MAX_PIECES 8
            std::uint8_t num_pivots;                       /* [2, 9] */
            std::uint16_t pivots[LAV_DOVI_MAX_PIECES + 1]; /* sorted ascending */
            std::array<std::uint8_t, LAV_DOVI_MAX_PIECES> mapping_idc{};

            /* polynomial */
            std::array<std::uint8_t, LAV_DOVI_MAX_PIECES> poly_order{};
            std::array<std::array<std::int64_t, 3U>, LAV_DOVI_MAX_PIECES> poly_coef{};

            /* mmr */
            std::array<std::uint8_t, LAV_DOVI_MAX_PIECES> mmr_order{};
            std::array<std::int64_t, LAV_DOVI_MAX_PIECES> mmr_constant{};
            std::int64_t mmr_coef[LAV_DOVI_MAX_PIECES][3 /* order - 1 */][7U];
        } curves[3U]; /* per component */

        /* Non-linear inverse quantization */
        std::uint8_t nlq_method_idc; // -1 none, 0 linear dz
        std::uint32_t num_x_partitions{};
        std::uint32_t num_y_partitions{};
        struct
        {
            std::uint16_t nlq_offset{};
            std::uint64_t vdr_in_max{};

            /* linear dz */
            std::uint64_t linear_deadzone_slope{};
            std::uint64_t linear_deadzone_threshold{};
        } nlq[3U]; /* per component */
    } Mapping;

    struct
    {
        std::uint8_t dm_metadata_id{};
        std::uint8_t scene_refresh_flag{};

        /**
         * Coefficients of the custom Dolby Vision IPT-PQ matrices. These are to be
         * used instead of the matrices indicated by the frame's colorspace tags.
         * The output of rgb_to_lms_matrix is to be fed into a BT.2020 LMS->RGB
         * matrix based on a Hunt-Pointer-Estevez transform, but without any
         * crosstalk. (See the definition of the ICtCp colorspace for more
         * information.)
         */
        std::array<double, 9U> ycc_to_rgb_matrix{};
        std::array<double, 3U> ycc_to_rgb_offset{};
        std::array<double, 9U> rgb_to_lms_matrix{};

        /**
         * Extra signal metadata (see Dolby patents for more info).
         */
        std::uint16_t signal_eotf{};
        std::uint16_t signal_eotf_param0{};
        std::uint16_t signal_eotf_param1{};
        std::uint32_t signal_eotf_param2{};
        std::uint8_t signal_bit_depth{};
        std::uint8_t signal_color_space{};
        std::uint8_t signal_chroma_format{};
        std::uint8_t signal_full_range_flag; /* [0, 3] */
        std::uint16_t source_min_pq{};
        std::uint16_t source_max_pq{};
        std::uint16_t source_diagonal{};
    } ColorMetadata;

    #define LAV_DOVI_MAX_EXTENSIONS 32
    struct
    {
        std::uint8_t level{};
        union {
            struct
            {
                /* L1 Per-frame brightness metadata */
                std::uint16_t min_pq{};
                std::uint16_t max_pq{};
                std::uint16_t avg_pq{};
            } Level1;
            struct
            {
                std::uint16_t target_max_pq{};
                std::uint16_t trim_slope{};
                std::uint16_t trim_offset{};
                std::uint16_t trim_power{};
                std::uint16_t trim_chroma_weight{};
                std::uint16_t trim_saturation_gain{};
                std::int16_t ms_weight{};
            } Level2;
            struct
            {
                std::uint16_t min_pq_offset{};
                std::uint16_t max_pq_offset{};
                std::uint16_t avg_pq_offset{};
            } Level3;
            struct
            {
                std::uint16_t anchor_pq{};
                std::uint16_t anchor_power{};
            } Level4;
            struct
            {
                /* Active area definition */
                std::uint16_t left_offset{};
                std::uint16_t right_offset{};
                std::uint16_t top_offset{};
                std::uint16_t bottom_offset{};
            } Level5;
            struct
            {
                /* Static HDR10 metadata */
                std::uint16_t max_luminance{};
                std::uint16_t min_luminance{};
                std::uint16_t max_cll{};
                std::uint16_t max_fall{};
            } Level6;
            /* level 7 is currently unused */
            struct
            {
                /* Extended version of level 2 */
                std::uint8_t target_display_index{};
                std::uint16_t trim_slope{};
                std::uint16_t trim_offset{};
                std::uint16_t trim_power{};
                std::uint16_t trim_chroma_weight{};
                std::uint16_t trim_saturation_gain{};
                std::uint16_t ms_weight{};
                std::uint16_t target_mid_contrast{};
                std::uint16_t clip_trim{};
                std::array<std::uint8_t, 6U> saturation_vector_field{};
                std::array<std::uint8_t, 6U> hue_vector_field{};
            } Level8;
            struct
            {
                /* Source display characteristics */
                std::uint8_t source_primary_index{};
                double white_point_x{ 0.0 };
                double white_point_y{ 0.0 };
                /* primaries are in R-G-B order */
                std::array<double, 3U> display_primaries_x{};
                std::array<double, 3U> display_primaries_y{};
            } Level9;
            struct
            {
                /* Target display characteristics */
                std::uint8_t target_display_index{};
                std::uint16_t target_max_pq{};
                std::uint16_t target_min_pq{};
                std::uint8_t target_primary_index{};
                double white_point_x{ 0.0 };
                double white_point_y{ 0.0 };
                /* primaries are in R-G-B order */
                std::array<double, 3U> display_primaries_x{};
                std::array<double, 3U> display_primaries_y{};
            } Level10;
            struct
            {
                std::uint8_t content_type{};
                std::uint8_t whitepoint{};
                std::uint8_t reference_mode_flag{};
            } Level11;
            struct
            {
                /* DMv2 info block, always present in samples with DMv2 metadata */
                std::uint8_t dm_mode{};
                std::uint8_t dm_version_index{};
            } Level254;
            std::array<std::uint8_t, 128U> Reserved{};
        };
    } Extensions[LAV_DOVI_MAX_EXTENSIONS];
};
#pragma pack(pop)

// -----------------------------------------------------------------
// 3D Plane Offset Side Data
// -----------------------------------------------------------------

// {F169B76C-75A3-49E6-A23A-14983EBF4370}
DEFINE_GUID(IID_MediaSideData3DOffset, 0xf169b76c, 0x75a3, 0x49e6, 0xa2, 0x3a, 0x14, 0x98, 0x3e, 0xbf, 0x43, 0x70);

#pragma pack(push, 1)
struct MediaSideData3DOffset
{
    // Number of valid offsets (up to 32)
    int offset_count{ 0 };

    // Offset Value, can be positive or negative
    // positive values offset closer to the viewer (move right on the left view, left on the right view)
    // negative values offset further away from the viewer (move left on the left view, right on the right view)
    std::array<int, 32U> offset{};
};
#pragma pack(pop)

// -----------------------------------------------------------------
// EIA-608/708 Closed Caption Data
// -----------------------------------------------------------------

// {40FEFD7F-85DD-4335-A804-8A33B0BF7B81}
DEFINE_GUID(IID_MediaSideDataEIA608CC, 0x40fefd7f, 0x85dd, 0x4335, 0xa8, 0x4, 0x8a, 0x33, 0xb0, 0xbf, 0x7b, 0x81);

// There is no struct definition. The data is supplied as a list of 3 byte CC data packets (control byte + cc_data1/2)

// -----------------------------------------------------------------
// Media Control Flags
// -----------------------------------------------------------------

// {B5411CE3-3B21-4FD6-80A8-CE682969F795}
DEFINE_GUID(IID_MediaSideDataControlFlags, 0xb5411ce3, 0x3b21, 0x4fd6, 0x80, 0xa8, 0xce, 0x68, 0x29, 0x69, 0xf7, 0x95);

// No struct definition, just a single DWORD for additional flags
enum MediaSideDataControlFlags
{
    MediaSideDataControlFlags_EndOfSequence = (1 << 0),
};
