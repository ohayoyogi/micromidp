/* microMIDP: optional platform dialog bridge for the Java look and feel. */
#include <kni.h>
#include <midpUtilKni.h>
#include <midpError.h>
#include <pcsl_string.h>
#include <string.h>
#include <vkvm_dialog.h>

KNIEXPORT KNI_RETURNTYPE_INT
KNIDECL(com_sun_midp_chameleon_input_BasicTextInputSession_dialogRequest0) {
    jint result = 0;
    jint constraints = KNI_GetParameterAsInt(1);
    jint max_size = KNI_GetParameterAsInt(2);
    KNI_StartHandles(2);
    GET_PARAMETER_AS_PCSL_STRING(3, label)
        GET_PARAMETER_AS_PCSL_STRING(4, text)
            const jbyte *label_bytes = pcsl_string_get_utf8_data(&label);
            const jbyte *text_bytes = pcsl_string_get_utf8_data(&text);
            if (label_bytes && text_bytes && max_size > 0 &&
                pcsl_string_utf8_length(&label) == (jsize)strlen((const char *)label_bytes) &&
                pcsl_string_utf8_length(&text) == (jsize)strlen((const char *)text_bytes)) {
                result = (jint)vkvm_dialog_request(vkvm_dialog_default(), constraints,
                    (unsigned)max_size, (const char *)label_bytes, (const char *)text_bytes);
            }
            if (text_bytes) pcsl_string_release_utf8_data(text_bytes, &text);
            if (label_bytes) pcsl_string_release_utf8_data(label_bytes, &label);
        RELEASE_PCSL_STRING_PARAMETER
    RELEASE_PCSL_STRING_PARAMETER
    KNI_EndHandles();
    KNI_ReturnInt(result);
}
KNIEXPORT KNI_RETURNTYPE_VOID
KNIDECL(com_sun_midp_chameleon_input_BasicTextInputSession_dialogCancel0) {
    vkvm_dialog_cancel(vkvm_dialog_default(), (uint32_t)KNI_GetParameterAsInt(1));
    KNI_ReturnVoid();
}
