#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
#include <vector>
#include <cstring>
#include <array>
#include <iomanip>

#include <stdio.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

using namespace std;

#define THREADCOUNT 16
#define PAGESIZE 8*1024*1024


const int kBRCMapHashSize = 1024;	
const int kBRCMapMaxCollisions = 8;	

struct BRCMapNode{
	char* city;
	long min;
	long max;
	long count;
	long long total;
	unsigned long secondaryHash;
};

class BRCMap {
public:
	BRCMap() : mMap{0}, mMapKeyCount{0} {
		mNodes = new BRCMapNode[kBRCMapHashSize * kBRCMapMaxCollisions];
		for(long n = 0; n < kBRCMapHashSize; n++) {
			mMap[n] = mNodes + (n*kBRCMapMaxCollisions);
		}
	}

	~BRCMap() {
		delete[] mNodes;
	}

	BRCMapNode* get(const char* city) {
		unsigned int h = hash(city);
		unsigned long sh = sechash(city);
		if(mMapKeyCount[h] > 0) {
			for(int i = 0; i < mMapKeyCount[h]; i++) {
				if(mMap[h][i].secondaryHash == sh) {
					return &mMap[h][i];
				}
			}
		}
		return NULL;
	}

	BRCMapNode* get_or_create(const char* city, unsigned int* pprehash, unsigned long* psechash) {
		unsigned int h;
		if(pprehash != NULL){
			h = *pprehash;
		} else {
			h = hash(city);
		}

		unsigned long sh;
		if(psechash != NULL){
			sh = *psechash;
		} else {
			sh = sechash(city);
		}
		
		if(mMapKeyCount[h] > 0) {
			for(int i = 0; i < mMapKeyCount[h]; i++) {
				if(mMap[h][i].secondaryHash == sh) {
					return &mMap[h][i];
				}
			}
		}

		mMapKeyCount[h]++;
		if(mMapKeyCount[h] >= kBRCMapMaxCollisions) {
			cout << "Map ERROR, maximum collision reach for hash:" << h << "  for city:" << city << std::endl;
			return NULL; 
		}

		mMap[h][mMapKeyCount[h]-1].city = strdup(city);
		mMap[h][mMapKeyCount[h]-1].min = 1000000;
		mMap[h][mMapKeyCount[h]-1].max = -1000000;
		mMap[h][mMapKeyCount[h]-1].total = 0;
		mMap[h][mMapKeyCount[h]-1].count = 0;
		mMap[h][mMapKeyCount[h]-1].secondaryHash = sh;
		
		return &mMap[h][mMapKeyCount[h]-1];
	}

	long maxCollisions() {
		long collisions = 0;

		for(int i = 0; i < kBRCMapHashSize; i++){
			if(mMapKeyCount[i] > collisions) {
				collisions = mMapKeyCount[i];
			}
		}

		return collisions;
	}

	vector<string>* getkeys() {
		vector<string>* res = new vector<string>();

		for(int i = 0; i < kBRCMapHashSize; i++){
			for(int k = 0; k < mMapKeyCount[i]; k++) {
				res->push_back(mMap[i][k].city);
			}
		}

		sort(res->begin(), res->end());

		return res;
	}

	void merge(BRCMap& bmap) {
		for(int i = 0; i < kBRCMapHashSize; i++){
			for(int k = 0; k < bmap.mMapKeyCount[i]; k++) {
				
				unsigned long bsechash = bmap.mMap[i][k].secondaryHash;
				bool found = false;

				for(int h = 0; h < mMapKeyCount[i]; h++) {
					if(mMap[i][h].secondaryHash == bsechash) {
						found = true;

						mMap[i][h].count += bmap.mMap[i][k].count;
						mMap[i][h].total += bmap.mMap[i][k].total;

						if(bmap.mMap[i][k].min < mMap[i][h].min) {
							mMap[i][h].min = bmap.mMap[i][k].min;
						}

						if(bmap.mMap[i][k].max > mMap[i][h].max) {
							mMap[i][h].max = bmap.mMap[i][k].max;
						}

						break;
					}
				}

				if(!found) {
					int h = mMapKeyCount[i];
					mMapKeyCount[i]++;
					mMap[i][h].city = strdup(bmap.mMap[i][h].city);
					mMap[i][h].count = bmap.mMap[i][k].count;
					mMap[i][h].total = bmap.mMap[i][k].total;
					mMap[i][h].min = bmap.mMap[i][k].min;
					mMap[i][h].max = bmap.mMap[i][k].max;
					mMap[i][h].secondaryHash = bmap.mMap[i][k].secondaryHash;
				}
			}
		}
	}

	void printkeys() {
		vector<string>* keys = getkeys();

		for (string city : *keys) {
			std::cout << city << " ";
		}
		cout << std::endl;
	}


protected:
	// hash fuction is hash_fnv1a
	unsigned int hash(const char*str) {	
		unsigned int h = 2166136261u;
		while(*str) {
			h ^= (unsigned char)(*str++);
			h *= 16777619u;
		}
		return h % kBRCMapHashSize;
	}

	unsigned long sechash(const char*str) {	
		unsigned long h = 14695981039346656037ul;
		while(*str) {
			h ^= (unsigned char)(*str++);
			h *= 1099511628211ul;
		}
		return h;
	}

private:
	BRCMapNode* mMap[kBRCMapHashSize];
	long mMapKeyCount[kBRCMapHashSize];
	BRCMapNode* mNodes;
};


//=================================================================================================
//=================================================================================================

// void prefetch_mmap(char* data, size_t size) {
//     long page_size = sysconf(_SC_PAGESIZE);
// 	cout << page_size << std::endl;
//     for (size_t i = 0; i < size; i += page_size) {
//         volatile char c = data[i]; // The 'volatile' keyword prevents the compiler from optimizing away the read
//     }
// }

//=================================================================================================
//=================================================================================================


void threadWorker(int id, int fd, size_t filesize, BRCMap* map) {
	BRCMapNode* node;

	// We divide the file size by thread count
	unsigned long long sizeByThread = filesize / THREADCOUNT;
	unsigned long long threadStartIdx = id*sizeByThread;

	//Last thread could be larger, to get the fractions
	if(id == THREADCOUNT-1) {
		sizeByThread = filesize - ((filesize / THREADCOUNT) * (THREADCOUNT-1));
	}
	unsigned long long threadEndIdx = threadStartIdx + sizeByThread - 1;
	unsigned long long fileIdx = threadStartIdx;

	bool working = true;


	// working variables
	char c;
	bool started = id==0 ? true : false;

	bool inCity = true;
	char city[256];
	int cityIdx = 0;
	unsigned int prehash = 2166136261u;
	unsigned long sechash = 14695981039346656037ul;

	bool isNegatif = false;
	long long temperature = 0;

	char* data;
	size_t dataRead = 0;
	int dataReadChunk = -1;
	unsigned long idx = 0;
	posix_memalign((void**)&data, 4096, PAGESIZE);


	while(working) {
		// Do we need more data? 
		// if(idx>=dataRead || dataRead==0) {
			dataReadChunk++;
			fileIdx = threadStartIdx + (dataReadChunk*PAGESIZE);

			dataRead = pread(fd, data, PAGESIZE, fileIdx);
			idx = 0;
		// }

		// On a new thread, start a the next new line
		if(!started) {
			while(true) {
				c = data[idx++];

				if(c == '\n') {
					started = true;
					break;
				}
			}
		}

		while(true) {
			if(idx >= dataRead) {
				// we need to read more from the file.
				break;
			}

			c = data[idx++];
			fileIdx++;

			if(inCity) {
				if(c == ';') {
					city[cityIdx] = 0;
					inCity = false;
				} else {
					city[cityIdx++] = c;

					prehash ^= (unsigned char)c;
					prehash *= 16777619u;

					sechash ^= (unsigned char)c;
					sechash *= 1099511628211ul;
				}
			} else {
				if(c == '-') {
					isNegatif = true;
				} else if (c == '.') {
					// do nothing
				} else if (c>='0' && c<='9') {
					temperature *= 10;
					temperature += c - '0';
				} 

				// if(fileIdx==1379515082) {
				// 	cout << "break";
				// }
				
				// finish the city/values if ready
				// new line or last char in the file
				if(c == '\n' || (fileIdx==filesize-1)) {

					if(isNegatif) {
						temperature *= -1;
					} 

					// add city and number into dict
					prehash %= kBRCMapHashSize;
					node = map->get_or_create(city, &prehash, &sechash);

					node->count++;
					node->total += temperature;
					
					if(temperature < node->min) {
						node->min = temperature;
					}

					if(temperature > node->max) {
						node->max = temperature;
					}

					//cout << city << "  " << temperature << "    fileidx: " << fileIdx << std::endl;

					if(fileIdx >= threadEndIdx) {
						// this thread is done
						working = false;
						break;
					}

					temperature = 0;
					isNegatif = false;
					cityIdx = 0;
					inCity = true;
					prehash = 2166136261u;
					sechash = 14695981039346656037ul;
				}
			}
		}
	}

	free(data);
}


//=================================================================================================
//=================================================================================================


int main(int /*argc*/, char** /*argv[]*/) {
	auto start = chrono::high_resolution_clock::now();

	const string filepath = "/mnt/ramdrive/1brc.txt";
	// const string filepath = "/Users/pallaire/devs/3rdparty/1brc/measurements.txt";
	//const string filepath = "/tmp/rdisk/measurements.txt";

	int fd = open(filepath.c_str(), O_RDONLY);

	struct stat st;
	fstat(fd, &st);
	size_t size = st.st_size;

	posix_fadvise(fd, 0, size, POSIX_FADV_WILLNEED);

	// char* data = (char*)mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
	// if(data == MAP_FAILED){
	// 	cout << "Mapping failed" << std::endl;
	// }
	// madvise(data, size, MADV_WILLNEED);

	// // Start prereader thread
	// thread prefetch_thread(prefetch_mmap, data, size);

	// // Get the native handle (pthread_t on POSIX systems)
	// pthread_t native_handle = prefetch_thread.native_handle();

	// // Example: Set to SCHED_RR policy with priority 10
	// struct sched_param param;
	// param.sched_priority = 10;
	// if (pthread_setschedparam(native_handle, SCHED_RR, &param) != 0) {
	// 	std::cerr << "Failed to set thread priority." << std::endl;
	// }	


	// Start worker threads
	BRCMap maps[THREADCOUNT];
	vector<thread> threads;
	for(int i = 0; i < THREADCOUNT; i++) {
		threads.emplace_back(threadWorker, i, fd, size, &maps[i]);
	}

	for(thread& t : threads) {
		t.join();
	}

	// prefetch_thread.join();

	// munmap(data, size);
	close(fd);


	for(int i = 1; i < THREADCOUNT; i++) {
		maps[0].merge(maps[i]);
	}




	auto totaltime = chrono::high_resolution_clock::now() - start;
	long long microseconds = chrono::duration_cast<chrono::microseconds>(totaltime).count();
	cout << "Total run time: " << microseconds << "us" << "   --->   " << (microseconds / 1000000.0f) << "s" << std::endl;
	cout << "File size: " << size << std::endl;


	// vector<string>* keys = maps[0].getkeys();
	// BRCMapNode* node;

    // // Set the precision to 1 for a single decimal place
	// cout << std::fixed;
    // cout << std::setprecision(1);

	// cout << "{";
	// for (string city : *keys) {
	// 	node = maps[0].get(city.c_str());
	// 	cout << city << "=" << node->min/10.0f << "," << (node->total/10.0f)/node->count << "," << node->max/10.0f << ", ";
	// }

	return 0;
}
