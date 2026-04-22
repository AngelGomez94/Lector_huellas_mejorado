#include <iostream>
#include <dpfpdd.h>
#include <dpfj.h>
#include <vector>
#include <fstream>
#include <cstring>
#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/buffer.h>

extern "C" {
	// --- FUNCIÓN NUEVA: Evita que la memoria RAM se llene ---
	__declspec(dllexport) void free_memory(char* ptr) {
		if (ptr != nullptr) {
			delete[] ptr;
		}
	}

	__declspec(dllexport) int init_library() {
		int result = dpfpdd_init();
		if (result == DPFPDD_SUCCESS) return 0;
		return -1;
	}

	__declspec(dllexport) int search_devices(std::string &device_name){
		unsigned int dev_cnt = 0;
		int result = dpfpdd_query_devices(&dev_cnt, nullptr); 
		if (result == DPFPDD_E_MORE_DATA || result == DPFPDD_SUCCESS) {
			DPFPDD_DEV_INFO* dev_infos = new DPFPDD_DEV_INFO[dev_cnt];
			for (unsigned int i = 0; i < dev_cnt; ++i) dev_infos[i].size = sizeof(DPFPDD_DEV_INFO);
			result = dpfpdd_query_devices(&dev_cnt, dev_infos);
			if (result == DPFPDD_SUCCESS && dev_cnt > 0) {
				device_name = dev_infos[0].name;
				delete[] dev_infos;
				return 0;
			}
			delete[] dev_infos;
		}
		return -1;
	}

	__declspec(dllexport) int open_device(std::string device_name, DPFPDD_DEV &hReader){
		char* device_name_cstr = const_cast<char*>(device_name.c_str());
		int result = dpfpdd_open(device_name_cstr, &hReader);
		if (result == DPFPDD_SUCCESS) return 0;
		return -1;
	}

	__declspec(dllexport) int close_device(DPFPDD_DEV hReader){
		int result = dpfpdd_close(hReader);
		if (result == DPFPDD_SUCCESS) return 0;
		return -1;
	}

	__declspec(dllexport) int capture_fid(DPFPDD_DEV hReader, unsigned int &fid_size, unsigned char* &fid_data){
		DPFPDD_IMAGE_FMT image_fmt = DPFPDD_IMG_FMT_ANSI381;
		DPFPDD_IMAGE_PROC image_proc = 0;
		unsigned int image_res = 500;
		DPFPDD_CAPTURE_PARAM capture_param = { sizeof(DPFPDD_CAPTURE_PARAM), image_fmt, image_proc, image_res }; 
		
		// --- TIMEOUT DE 10 SEGUNDOS (Evita que Python se congele) ---
		unsigned int timeout = 10000; 
		
		unsigned int image_size = 0; 
		unsigned char* image_data = nullptr; 
		DPFPDD_CAPTURE_RESULT capture_result = { sizeof(DPFPDD_CAPTURE_RESULT) }; 

		int result = dpfpdd_capture(hReader, &capture_param, timeout, &capture_result, &image_size, image_data);
		if (result == DPFPDD_E_MORE_DATA) {
			image_data = new unsigned char[image_size];
			result = dpfpdd_capture(hReader, &capture_param, timeout, &capture_result, &image_size, image_data);
			if (result == DPFPDD_SUCCESS && capture_result.success) {
				fid_size = image_size;
				fid_data = image_data;
				return 0;
			}
			delete[] image_data;
		}
		return -1; // Falló la captura o se acabó el tiempo
	}

	__declspec(dllexport) int transform_fid_to_fmd(unsigned int fid_size, unsigned char* fid_data, unsigned char* &generated_fmd, unsigned int &generated_fmd_size){
		DPFJ_FID_FORMAT fid_type = DPFJ_FID_ANSI_381_2004;
		DPFJ_FMD_FORMAT fmd_type = DPFJ_FMD_ANSI_378_2004;
		unsigned int fmd_size = MAX_FMD_SIZE; 
		unsigned char* fmd  = new unsigned char[fmd_size];
		int result = dpfj_create_fmd_from_fid(fid_type, fid_data, fid_size, fmd_type, fmd, &fmd_size);
		if (result == DPFPDD_SUCCESS && fmd_size > 0) {
			generated_fmd = fmd;
			generated_fmd_size = fmd_size;
			return 0;
		}
		delete[] fmd;
		return -1;
	}

	__declspec(dllexport) int compare_fmds(unsigned int fmd_size, unsigned char* fmd, unsigned int fmd2_size, unsigned char* fmd2, unsigned int &score){
		DPFJ_FMD_FORMAT fmd_type = DPFJ_FMD_ANSI_378_2004;
		int view_index = 0;
		int result = dpfj_compare(fmd_type, fmd, fmd_size, view_index, fmd_type, fmd2, fmd2_size, view_index, &score);
		if (result == DPFPDD_SUCCESS && score < 2000) {
			return 1; // Coinciden
		}
		return 0; // No coinciden
	}

	std::string convert_fmd_to_base64(const unsigned char* fmd, unsigned int fmd_size) {
		BIO* bio, *b64;
		BUF_MEM* bufferPtr;
		b64 = BIO_new(BIO_f_base64());
		bio = BIO_new(BIO_s_mem());
		bio = BIO_push(b64, bio);
		BIO_set_flags(bio, BIO_FLAGS_BASE64_NO_NL);
		BIO_write(bio, fmd, fmd_size);
		BIO_flush(bio);
		BIO_get_mem_ptr(bio, &bufferPtr);
		std::string base64_data(bufferPtr->data, bufferPtr->length);
		BIO_free_all(bio);
		return base64_data;
	}

	std::vector<unsigned char> convert_base64_to_fmd(const std::string& base64_data) {
		BIO* bio, *b64;
		std::vector<unsigned char> fmd;
		b64 = BIO_new(BIO_f_base64());
		bio = BIO_new_mem_buf(base64_data.data(), base64_data.length());
		bio = BIO_push(b64, bio);
		BIO_set_flags(bio, BIO_FLAGS_BASE64_NO_NL);
		fmd.resize((base64_data.length() * 3) / 4);
		int decoded_length = BIO_read(bio, fmd.data(), fmd.size());
		if (decoded_length > 0) fmd.resize(decoded_length);
		BIO_free_all(bio);
		return fmd;
	}

	__declspec(dllexport) DPFPDD_DEV get_reader_data(){
		init_library();
		std::string device_name;
		search_devices(device_name);
		DPFPDD_DEV hReader = NULL; 
		open_device(device_name, hReader);
		return hReader;
	}

	__declspec(dllexport) const char* python_read_fingerprint_and_get_base64_string() {
		DPFPDD_DEV hReader = get_reader_data();
		unsigned int fid_size;
		unsigned char* fid_data;
		
		// --- CONTROL DE ERRORES: Validar que la captura fue exitosa ---
		if (capture_fid(hReader, fid_size, fid_data) != 0) {
			close_device(hReader);
			char* result = new char[1]; result[0] = '\0'; // Devuelve string vacío si hay error/timeout
			return result; 
		}

		unsigned char* fmd = nullptr;
		unsigned int fmd_size = 0; 
		transform_fid_to_fmd(fid_size, fid_data, fmd, fmd_size);
		
		std::string fmd_base64_str = convert_fmd_to_base64(fmd, fmd_size);
		
		char* result = new char[fmd_base64_str.size() + 1]; 
		std::strcpy(result, fmd_base64_str.c_str());
		
		// Liberar memoria interna de C++
		delete[] fid_data;
		delete[] fmd;
		close_device(hReader);
		
		return result; 
	}

	__declspec(dllexport) int python_compare_base64_string_with_finger(const char* input_base64_str){
		std::string base64_str = std::string(input_base64_str);
		DPFPDD_DEV hReader = get_reader_data();
		unsigned int fid_size;
		unsigned char* fid_data;
		
		if (capture_fid(hReader, fid_size, fid_data) != 0) {
			close_device(hReader);
			return 0; // Falla si no se detecta el dedo a tiempo
		}

		unsigned char* fmd = nullptr;
		unsigned int fmd_size = 0; 
		transform_fid_to_fmd(fid_size, fid_data, fmd, fmd_size);

		std::vector<unsigned char> fmd_vect = convert_base64_to_fmd(base64_str);
		unsigned int fmd2_size = fmd_vect.size(); 
		unsigned char* fmd2 = fmd_vect.data();

		unsigned int score;
		int comparision_result = compare_fmds(fmd_size, fmd, fmd2_size, fmd2, score);
		
		delete[] fid_data;
		delete[] fmd;
		close_device(hReader);
		
		return comparision_result;
	}
}