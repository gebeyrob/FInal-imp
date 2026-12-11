#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>

#define SLOT_SIZE 8
// BMP header offsets
// reference: https://en.wikipedia.org/wiki/BMP_file_format
#define BMP_PIXEL_OFFSET 10
#define BMP_WIDTH_OFFSET 18
#define BMP_HEIGHT_OFFSET 22
#define BMP_COLOR_DEPTH_OFFSET 28 // recall this is two bytes
#define BMP_HEADER_SIZE 54

// QOI header and refrence 
//https://github.com/phoboslab/qoi/blob/master/qoibench.c
//https://qoiformat.org/

// qoi_header {
//  char magic[4]; // magic bytes "qoif"
//  uint32_t width; // image width in pixels (BE)
//  uint32_t height; // image height in pixels (BE)
//  uint8_t channels; // 3 = RGB, 4 = RGBA
//  uint8_t colorspace; // 0 = sRGB with linear alpha
//  // 1 = all channels linear
// };

#define QOI_WIDTH_OFFSET 4
#define QOI_HEIGHT_OFFSET 8
#define QOI_CHANNEL_OFFSET 12
#define QOI_COLORSPACE_OFFSET 13
#define QOI_HEADER_SIZE 14
#define QOI_END_MARKER 8
#define QOI_HEADER_OFFSET_T 22

//QOI opcodes
#define QOI_OP_INDEX 0x00 // 00xxxxxx
#define QOI_OP_DIFF 0x40 // 01xxxxxx
#define QOI_OP_LUMA 0x80 // 10xxxxxx
#define QOI_OP_RUN 0xC0 // 11xxxxxx
#define QOI_OP_RGB 0xFE // 11111110
#define QOI_OP_RGBA 0xFF // 11111111
#define QOI_MASK_2 0xC0 // for 2-bit tags
// and hash fucn
#define QOI_C_HASH(px) \
 (((px).r * 3 + (px).g * 5 + (px).b * 7 + (px).a * 11) & 63)


// for now, later we should use a sys check to find our cpu count
#define MAX_THREADS 4


// either "#RRGGBB " or "#RRGGBB\n" = 8 bytes per pixel
// First is the color struct for a single pixel
typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
} pixel_t;

// then metadata struct for the image (image_info_t)
typedef struct {
    uint32_t width; 
    uint32_t height;
    uint32_t total_pixels; 
    size_t pixel_offset; 
    size_t row_size;
} image_info_t;

// thread arg stuct is needed as well
typedef struct {
    const pixel_t* pixels;
    char* out_buf;
    uint32_t width;
    uint32_t start_idx;
    uint32_t end_idx;
} thread_arg_t;

static const char HEX_DIGITS[] = "0123456789ABCDEF";

// helper for reading 32-bit big-edin integers
static uint32_t read_BE32(const uint8_t* shift){
    return ((uint32_t)shift[0] << 24) | ((uint32_t)shift[1] << 16) 
    | ((uint32_t)shift[2] << 8) | ((uint32_t)shift[3]);
}



/**
 * 
 * this is our format and makeshift lookup tabel
 */
void* pixel_hex_lookup(void* arg){
    thread_arg_t* threadd = (thread_arg_t*)arg;

    for (uint32_t i = threadd->start_idx; i < threadd->end_idx; i++){
        pixel_t pix = threadd->pixels[i];
        char* slot = threadd->out_buf + (size_t)i * SLOT_SIZE;

        slot[0] = '#';
        slot[1] = HEX_DIGITS[pix.r >> 4];
        slot[2] = HEX_DIGITS[pix.r & 0xF];
        slot[3] = HEX_DIGITS[pix.g >> 4];
        slot[4] = HEX_DIGITS[pix.g & 0xF];
        slot[5] = HEX_DIGITS[pix.b >> 4];
        slot[6] = HEX_DIGITS[pix.b & 0xF];
        if((i + 1) % threadd->width == 0){
            slot[7] = '\n';
        } else {
            slot[7] = ' ';
        }
    }
    return NULL;
}


/**
 * Decided the number of thread we need per any given work, based on the 
 * number of cpus we have (maybe in the future?)
 */

char* convert_pixels2_hex(const pixel_t* pixels, const image_info_t* info){
    // first we allocate output buffer
    size_t out_p_size = (size_t)info->total_pixels * SLOT_SIZE;
    char* out_buffer = malloc(out_p_size + 1);

    if (out_buffer == NULL) {
        perror("Malloc failed from conver func\n");
        return NULL;
    }

    // now is where we figure out what threads gets what index for start and end
    uint32_t num_threads = info->total_pixels / 4096;

    // if its small, only use one thread
    if(num_threads < 1){
        num_threads = 1;
    } 
    
    // if not a small file then allocate the proper amout of workers
    if(num_threads > MAX_THREADS){
        num_threads = MAX_THREADS;
    }

    // now we make the threads
    pthread_t threads[MAX_THREADS];
    thread_arg_t args[MAX_THREADS];

    // now we split the total_pixel
    uint32_t chunk = info->total_pixels / num_threads;

    for(uint32_t t = 0; t < num_threads; t++){
        args[t].pixels = pixels;
        args[t].out_buf = out_buffer;
        args[t].width = info->width;
        args[t].start_idx = t * chunk;

        if(t == num_threads - 1){
            args[t].end_idx = info->total_pixels;
        } else {
            args[t].end_idx = (t + 1) * chunk;
        }
        
        if(pthread_create(&threads[t], NULL, pixel_hex_lookup, &args[t]) != 0){
            perror("pthread_create failed");
            // loop thru a join all of then after they are done
            for(uint32_t j =0; j<t; j++){
                pthread_join(threads[j], NULL);
            }
            free(out_buffer);
            return NULL;
        }
    }

    // after we wait for all the threads to finsih
    for(uint32_t t =0; t< num_threads; t++){
        pthread_join(threads[t], NULL);
    }

    out_buffer[out_p_size] = '\0';
    return out_buffer;
}

void render2_terminal(const pixel_t* pixels, const image_info_t* info){
    for(uint32_t i =0; i < info->height; i++){
        for(uint32_t j =0; j < info->width; j++){
            pixel_t pix = pixels[(size_t)i * info->width + j];
            printf("\033[48;2;%u;%u;%um ",pix.r, pix.g, pix.b);
        }
        printf("\033[0m\n");
    }
}


/********************
 * Decoders
 */

/**
 * Decodes a 24-bit uncompressed BMP into a flat RGB pixel_t array
 * then it fills our needed info using the image metadata, 
 * and returns null on error.
 */
pixel_t* bmp_decoder( const uint8_t* file_data, size_t file_size, image_info_t* info){
    // check if its too small fist
    if(file_size < BMP_HEADER_SIZE){
        fprintf(stderr, "File too small to be a BMP.\n");
        return NULL;
    }
    
    // check to make sure its a 24-bit
    // little-endian check too
    if(file_data[BMP_COLOR_DEPTH_OFFSET] != 24 || file_data[BMP_COLOR_DEPTH_OFFSET +1] != 0){
        fprintf(stderr, "Only 24-bit BMP files are supported.\n");
        return NULL;
    }

    //image metadata extractoin

    memcpy(&info->width, file_data + BMP_WIDTH_OFFSET, 4);
    memcpy(&info->height, file_data + BMP_HEIGHT_OFFSET, 4);
    info->pixel_offset = 0;
    memcpy(&info->pixel_offset, file_data + BMP_PIXEL_OFFSET, 4);

    if(info->width == 0 || info->height == 0){
        fprintf(stderr, "Invalid BMP dimensions.\n");
        return NULL;
    }

    // pixels total
    info->total_pixels = info->width * info->height;

     // calculate the size of each row in bytes
    size_t row_size = (size_t) info->width * 3; // 3 bc is 24-bit

    // account for BMP padding
    while(row_size % 4 != 0){
        row_size++; // skip to the next multiple of 4
    }
    info->row_size = row_size;

    // maybe do a check here before reading it


    // allocate memory for the 1D flatten pixel array
    pixel_t* pixels = malloc(info->total_pixels * sizeof(pixel_t));
    //check
    if (pixels == NULL) {
        perror("Malloc Failed");
        return NULL;
    }
    
    const uint8_t* pixel_data = file_data + info->pixel_offset;

    // decode the pixel data
    for (uint32_t i = 0; i < info->height; i++){
        for (uint32_t j = 0; j < info->width; j++){

            // position in the BMP file
            size_t row_offset = (size_t)(info->height - 1 - i) * row_size;
            size_t pixel_offset = (size_t) j * 3;
            size_t offset = row_offset + pixel_offset;

            // index in our flattened array
            size_t index = (size_t) i * info->width + j;

            pixels[index].r = pixel_data[offset + 2];
            pixels[index].g = pixel_data[offset + 1];
            pixels[index].b = pixel_data[offset];
        }
    }

    return pixels;
}


/**
 * Decodes a 32-bit compressed QOI file into a flat RGB pixel_t array
 * then it fills our needed info using the image metadata, 
 * and returns null on error.
 */
pixel_t* qoi_decoder( const uint8_t* file_data, size_t file_size, image_info_t* info){
    // check if its too small fist
    if(file_size < QOI_HEADER_OFFSET_T){
        fprintf(stderr, "File too small to be a QOI.\n");
        return NULL;
    }

    info->width = read_BE32(file_data + QOI_WIDTH_OFFSET);
    info->height = read_BE32(file_data + QOI_HEIGHT_OFFSET);
   
    uint8_t chann = file_data[QOI_CHANNEL_OFFSET];
    uint8_t color_sp = file_data[QOI_COLORSPACE_OFFSET];

    // check here maybe

    // total
    info->total_pixels = info->width * info->height;

    // allocate memory for the 1D flatten pixel array
    pixel_t* pixels = malloc((size_t)info->total_pixels * sizeof(pixel_t));
    //check
    if (pixels == NULL) {
        perror("Malloc Failed");
        return NULL;
    }

    typedef struct {
        uint8_t r, g, b, a;
    } qoi_px_t;
    //A running array[64] (zero-initialized) of previously seen pixel
    //values is maintained by the encoder and decoder
    qoi_px_t index[64] = {0};
    qoi_px_t px = {0, 0, 0, 255};

    int run = 0;
    size_t pos = QOI_HEADER_SIZE;
    size_t endof_chunk = file_size - QOI_END_MARKER;

    for(uint32_t i =0; i < info->total_pixels; i++){
        if(run > 0){
            run--;
        } else {
            if (pos >= endof_chunk){
                fprintf(stderr, "unexpected end of qoi.\n");
                free(pixels);
                return NULL;
            }
            
            uint8_t imag = file_data[pos++];

            // check what type of QOI file we have 
            if(imag == QOI_OP_RGB){
                if(pos + 3 > endof_chunk){
                    free(pixels);
                    return NULL;
                }
                //if not end of chunk then set the rgb
                px.r = file_data[pos++];
                px.g = file_data[pos++];
                px.b = file_data[pos++];

                index[QOI_C_HASH(px)] = px;

            } else if (imag == QOI_OP_RGBA){
                if(pos + 4 > endof_chunk){
                    free(pixels);
                    return NULL;
                }
                //if not end of chunk then set the rgba
                px.r = file_data[pos++];
                px.g = file_data[pos++];
                px.b = file_data[pos++];
                px.a = file_data[pos++];

                index[QOI_C_HASH(px)] = px;

            } else {
                // so now we have 4 opcodes left and they are all 2-bit, 
                // we can just do a switch case for which ever

                switch(imag & QOI_MASK_2){
                    case QOI_OP_INDEX:
                        px = index[imag];
                        break;

                    case QOI_OP_DIFF:
                        px.r += ((imag >> 4) & 0x03) -2;
                        px.g += ((imag >> 2) & 0x03) -2;
                        px.b += (imag & 0x03) -2;
                        index[QOI_C_HASH(px)] = px;
                        break;

                    case QOI_OP_LUMA: {
                        if (pos >= endof_chunk){
                            free(pixels);
                            return NULL;
                        }
                        uint8_t imag2 = file_data[pos++];
                        int diff = (imag & 0x3F) -32;
                        px.r += diff - 8 +((imag2 >> 4) & 0x0F);
                        px.g += diff;
                        px.b += diff - 8 + (imag2 & 0x0F);
                        index[QOI_C_HASH(px)] = px;
                        break;
                    }

                    case QOI_OP_RUN:
                        run = (imag & 0x3F);
                        break;
                }
            }   
        }
        pixels[i].r = px.r;
        pixels[i].g = px.g;
        pixels[i].b = px.b;
    }
    return pixels;
}


int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <image.bmp>\n", argv[0]);
        return 1;
    }
    // if chek passsed then open and mmap the input file 
    int inp_f = open(argv[1], O_RDONLY) ;
    //check
    if (inp_f == -1) {
        perror ("open");
        return 1;
    }

    struct stat metadata;
    if (fstat(inp_f, &metadata) == -1) {
        perror("fstat failed\n");
        close(inp_f);
        return 1;
    }
    // check
    if(metadata.st_size < 8){
        fprintf(stderr, "File too small.\n");
        close(inp_f);
        return 1;
    }


    uint8_t* inp_fdata = mmap(NULL, metadata.st_size, PROT_READ, MAP_PRIVATE, inp_f, 0);
    // check if passed
    if (inp_fdata == MAP_FAILED) {
        perror ("mmap failed to open the file" ) ;
        close(inp_f);
        return 1;
    }
    close(inp_f);
    
    // linix io says we can call madvise
    madvise(inp_fdata, metadata.st_size, MADV_SEQUENTIAL);

    image_info_t info;
    pixel_t* pixels = NULL;

    // then check BMP magic header ("BM") and 24-bit color depth
    if (inp_fdata[0] == 'B' && inp_fdata[1] == 'M'){
        pixels = bmp_decoder(inp_fdata, metadata.st_size, &info);
    }else if (inp_fdata[0] == 'q' && inp_fdata[1] == 'o' &&
    inp_fdata[2] == 'i' && inp_fdata[3] == 'f'){

        pixels = qoi_decoder(inp_fdata, metadata.st_size, &info);
    // } else if () add more check here for other formats
    } else {
        fprintf(stderr, "Unsupported image format.\n");
        munmap(inp_fdata, metadata.st_size);
        return 1;
    }
    //no need to keep the raw file anymore since we copied it
    munmap(inp_fdata, metadata.st_size);

    if(pixels == NULL) {
        return 1;
    }

    if(argc == 3 && (strcmp(argv[2], "-v") == 0)){
        render2_terminal(pixels, &info);
    } else {
        // now we convert the decoed pixels to our format
        char* out_buffer = convert_pixels2_hex(pixels, &info);
        // check if null
        if(out_buffer == NULL){
            free(pixels);
            return 1;
        }
        // now we write out the final result in one go
        fwrite(out_buffer, 1, (size_t)info.total_pixels * SLOT_SIZE, stdout);
        free(out_buffer);
    }

    free(pixels);
    return 0;
}