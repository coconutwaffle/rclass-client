#include <iostream>



extern int test1();
extern int test3();


int main(int argc, char **argv)
{
    if(argc > 1)
    {
        int nums = argv[1][0] - '0';
        switch (nums)
        {
        case 1:
            test1();
            break;
        case 3:
            test3();
        default:
            break;
        }
    }

    std::cout << "Hello, World!" << std::endl;
    return 0;
}

