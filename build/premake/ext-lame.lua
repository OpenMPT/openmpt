
 project "lame"
  uuid "b545694a-ce2a-44f8-ba88-147c36369308"
  language "C"
  location ( "%{wks.location}" .. "/ext" )
  mpt_kind "shared"
  targetname "openmpt-lame"

	mpt_use_mpg123()

  includedirs { "../../include/lame/include" }
  includedirs { "../../include/lame/libmp3lame" }
  includedirs { "../../include/lame" }
  includedirs { "../../build/premake/inc/lame" }
	filter {}
	files {
		"../../include/lame/include/lame.def",
	}
	files {
		"../../include/lame/include/lame.h",
	}
	files {
		"../../include/lame/configMS.h",
	}
	files {
		"../../include/lame/mpglib/mpglib.h",
	}
	files {
		"../../include/lame/libmp3lame/bitstream.c",
		"../../include/lame/libmp3lame/bitstream.h",
		"../../include/lame/libmp3lame/encoder.c",
		"../../include/lame/libmp3lame/encoder.h",
		"../../include/lame/libmp3lame/fft.c",
		"../../include/lame/libmp3lame/fft.h",
		"../../include/lame/libmp3lame/fft_pvt.h",
		"../../include/lame/libmp3lame/gain_analysis.c",
		"../../include/lame/libmp3lame/gain_analysis.h",
		"../../include/lame/libmp3lame/id3tag.c",
		"../../include/lame/libmp3lame/id3tag.h",
		"../../include/lame/libmp3lame/l3side.h",
		"../../include/lame/libmp3lame/lame.c",
		"../../include/lame/libmp3lame/lame_global_flags.h",
		"../../include/lame/libmp3lame/lame-analysis.h",
		"../../include/lame/libmp3lame/machine.h",
		"../../include/lame/libmp3lame/mpglib_interface.c",
		"../../include/lame/libmp3lame/newmdct.c",
		"../../include/lame/libmp3lame/newmdct.h",
		"../../include/lame/libmp3lame/obsolte_api.h",
		"../../include/lame/libmp3lame/presets.c",
		"../../include/lame/libmp3lame/psymodel.c",
		"../../include/lame/libmp3lame/psymodel.h",
		"../../include/lame/libmp3lame/quantize.c",
		"../../include/lame/libmp3lame/quantize.h",
		"../../include/lame/libmp3lame/quantize_pvt.c",
		"../../include/lame/libmp3lame/quantize_pvt.h",
		"../../include/lame/libmp3lame/reservoir.c",
		"../../include/lame/libmp3lame/reservoir.h",
		"../../include/lame/libmp3lame/set_get.c",
		"../../include/lame/libmp3lame/set_get.h",
		"../../include/lame/libmp3lame/tables.c",
		"../../include/lame/libmp3lame/tables.h",
		"../../include/lame/libmp3lame/takehiro.c",
		"../../include/lame/libmp3lame/util.c",
		"../../include/lame/libmp3lame/util.h",
		"../../include/lame/libmp3lame/vbrquantize.c",
		"../../include/lame/libmp3lame/vbrquantize.h",
		"../../include/lame/libmp3lame/VbrTag.c",
		"../../include/lame/libmp3lame/VbrTag.h",
		"../../include/lame/libmp3lame/VbrTagCrc.h",
		"../../include/lame/libmp3lame/version.c",
		"../../include/lame/libmp3lame/version.h",
	}
	files {
		"../../include/lame/libmp3lame/vector/avx2_choose_table.c",
		"../../include/lame/libmp3lame/vector/avx2_quantize_lines.c",
		"../../include/lame/libmp3lame/vector/avx512_quantize_lines.c",
		"../../include/lame/libmp3lame/vector/lame_intrin.h",
		"../../include/lame/libmp3lame/vector/neon_choose_table.c",
		"../../include/lame/libmp3lame/vector/xmm_calc_sfb_noise.c",
		"../../include/lame/libmp3lame/vector/xmm_choose_table.c",
		"../../include/lame/libmp3lame/vector/xmm_quant_kernel.h",
		"../../include/lame/libmp3lame/vector/xmm_quantize_lines.c",
		"../../include/lame/libmp3lame/vector/xmm_quantize_sub.c",
	}
	defines {
		"HAVE_CONFIG_H",
		"HAVE_MPG123",
	}
  filter {}
	filter { "action:vs*" }
	filter {}
	filter { "action:vs*" }
		filter { "action:vs*", "action:vs2017" }
			buildoptions {
				"/wd4028",
			}
		filter {}
	filter { "action:vs*" }
		buildoptions { "/wd6031", "/wd6262" } -- analyze
	filter {}
		if _OPTIONS["clang"] then
			buildoptions {
				"-Wno-unused-but-set-variable",
				"-Wno-unused-const-variable",
				"-Wno-unused-function",
			}
		end
	filter {}

function mpt_use_lame ()
	filter {}
	filter { "action:vs*" }
		includedirs {
			"../../include/lame/include",
		}
	filter { "not action:vs*" }
		externalincludedirs {
			"../../include/lame/include",
		}
	filter {}
	links {
		"lame",
	}
	filter {}
end
