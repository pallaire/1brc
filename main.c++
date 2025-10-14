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

#define THREADCOUNT 32
#define PAGESIZE 4*1024*1024


const int kBRCMapHashSize = 512;	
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

void filereaderthread(int fd, char* data, unsigned long* progression, size_t size) {
	unsigned long blockSize = (size / THREADCOUNT) + 1;
	unsigned long blockSizeLast = size - ((THREADCOUNT-1) * blockSize);
	unsigned long readsomething = true;

	while(readsomething) {
		readsomething = false;

		for(unsigned long t = 0; t < THREADCOUNT; t++) {
			unsigned long blockSizeCurrent = blockSize;
			if(t == THREADCOUNT-1) {
				blockSizeCurrent = blockSizeLast;
			}

			unsigned long offset = (t*blockSize) + progression[t];
			unsigned long toread = blockSizeCurrent - progression[t];
			if(toread > PAGESIZE) {
				toread = PAGESIZE;
			}

			if(toread > 0) {
				progression[t] += pread(fd, data+offset, toread, offset);
				readsomething = true;
			}

			// cout << t << " - " << progression[t] << " / "<< blockSizeCurrent << std::endl; 
		}
	}

	// cout << "Whole file read done" << std::endl;
}

//=================================================================================================
//=================================================================================================


void threadWorker(int id, char* data, unsigned long* progression, size_t size, BRCMap* map) {
	BRCMapNode* node;

	unsigned long blockSize = (size / THREADCOUNT) + 1;
	unsigned long blockSizeLast = size - ((THREADCOUNT-1) * blockSize);
	unsigned long blockSizeCurrent = blockSize;
	if(id == THREADCOUNT-1) {
		blockSizeCurrent = blockSizeLast;
	}

	// working variables
	char c;
	bool started = id==0 ? true : false;
	bool working = true;

	bool inCity = true;
	char city[256];
	int cityIdx = 0;
	unsigned int prehash = 2166136261u;
	unsigned long sechash = 14695981039346656037ul;

	bool isNegatif = false;
	long long temperature = 0;

	unsigned long startIdx = id*blockSize;
	unsigned long idx = startIdx;

	unsigned long yc = 0;

	while(working) {
		// Do we need more data? 
		if(	progression[id]==0 || 
			(progression[id]<blockSizeCurrent && idx==startIdx+progression[id]) )
		{ // We have reached the last byte read, we need to wait for more.
			yc++;
			// std::this_thread::yield();
			std::this_thread::sleep_for(std::chrono::microseconds(250));
			continue;
		}

		// On a new thread, start a the next new line
		if(!started) {
			c = data[idx++];
			if(c == '\n') {
				started = true;
			}
			continue;
		}

		c = data[idx++];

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
			
			// finish the city/values if ready
			// new line or last char in the file
			if(	c == '\n' || 
				(id==(THREADCOUNT-1) && (idx==size-1))
			  ) {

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

				if( (idx > id*blockSize+blockSizeCurrent) || 
				(id==(THREADCOUNT-1) && (idx==size-1)) ) {
					// this thread is done
					cout << id << "   thread done. yeld count: " << yc << std::endl;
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

	// data buffer
	char* data;
	posix_memalign((void**)&data, 4096, size);

	unsigned long progression[THREADCOUNT] = {0};
	thread reader(filereaderthread, fd, data, &progression[0], size);

	// Start worker threads
	BRCMap maps[THREADCOUNT];
	vector<thread> threads;
	for(int i = 0; i < THREADCOUNT; i++) {
		threads.emplace_back(threadWorker, i, data, progression, size, &maps[i]);
	}

	for(thread& t : threads) {
		t.join();
	}

	reader.join();
	close(fd);

	// // check hash of the file:
	// unsigned long long hash = 14695981039346656037ul;
	// for(unsigned long i = 0; i < size; i++) {
	// 	hash ^= (unsigned char)data[i];
	// 	hash *= 1099511628211ul;
	// }
	// cout << "Final hash of the input file: " << hash << std::endl;
	// cout << "                It should be: 11242448686111736077" << std::endl;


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
