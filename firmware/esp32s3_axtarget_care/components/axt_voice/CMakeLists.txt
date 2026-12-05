idf_component_register(
    SRCS "axt_voice.c" "axt_mfcc.c" "axt_model.c" "axt_vote.c" "voice_model_demo.c"
    INCLUDE_DIRS "include"
    REQUIRES axt_audio esp_timer
)
