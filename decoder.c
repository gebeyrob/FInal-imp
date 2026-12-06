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
    uint32_t pixel_offset;
} image_info_t;

// thread arg stuct is needed as well


// and a helper to do the finding out how many threads we would need 


int main(int argc, char** argv) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <image.bmp>\n", argv[0]);
        return 1;
    }
    // if chek passsed then open and mmap the input file 
    int fd = open(argv [1], O_RDONLY) ;

    //check
    if (fd == -1) {
        perror ("open");
        return 1;
    }
    
    struct stat st;
    
    if (fstat(fd, &st) == -1) {
        perror("'fstat");
        close (fd);
        return 1;
    }

    // check if its too small as well, for now tho we can test with smaller sizes
    if (st.st_size < 54) {
        fprintf(stderr, "File too small to be a BMP.\n");
        close (fd);
        return 1;
    }

    uint8_t* file_data = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    // check if passed
    if (file_data == MAP_FAILED) {
        perror ("mmap" ) ;
        close (fd) ;
        return 1;
    }
    
    // then check BMP magic header ("BM") and 24-bit color depth
    if (file_data[0] != 'B' || file_data[1] != 'M' ||
        file_data[BMP_COLOR_DEPTH_OFFSET] != 24 ||
        file_data[BMP_COLOR_DEPTH_OFFSET +1] != 0) {
        fprintf(stderr, "Not a valid BMP file.\n");
        munmap(file_data, st.st_size);
        close (fd) ;
        return 1;
    }

    //image metadata extractoin
    image_info_t info;
    memcpy(&info.width, file_data + BMP_WIDTH_OFFSET, 4);
    memcpy(&info.height, file_data + BMP_HEIGHT_OFFSET, 4);
    memcpy(&info.pixel_offset, file_data + BMP_PIXEL_OFFSET, 4);

    // pixels total
    info.total_pixels = info.width * info.height;

    // allocate memory for the 1D flatten pixel array
    pixel_t* pixels = malloc(info.total_pixels * sizeof(pixel_t));

    //check
    if (pixels == NULL) {
        perror("malloc");
        munmap(file_data, st.st_size);
        close (fd);
        return 1;
    }

    // calculate the size of each row in bytes
    size_t row_size = (size_t) info.width * 3; // 3 bc is 24-bit

    // account for BMP padding
    while(row_size % 4 != 0){
        row_size++; // skip to the next multiple of 4
    }

    uint8_t* pixel_data = file_data + info.pixel_offset;

    // decode the pixel data
    for (uint32_t i = 0; i < info.height; i++){
        for (uint32_t j = 0; j < info.width; j++){

            // position in the BMP file
            size_t row_offset = (info.height - 1 - i) * row_size;
            size_t pixel_offset = (size_t) j * 3;
            size_t offset = row_offset + pixel_offset;

            // index in our flattened array
            size_t index = (size_t) i * info.width + j;

            pixels[index].r = pixel_data[offset + 2];
            pixels[index].g = pixel_data[offset + 1];
            pixels[index].b = pixel_data[offset];
        }
    }

    // test print the pixel values, in terminal: ./decoder images/meme.bmp | head -n 100
    //for(uint32_t i = 0; i < info.total_pixels; i++){
    //    printf("Pixel %u: (%d, %d, %d)\n", i, pixels[i].r, pixels[i].g, pixels[i].b);
    //}

    free(pixels);
    munmap(file_data, st.st_size);
    close(fd);
    return 0;
}