tool = executable('convert_font', 'convert_font.c')

cursor = custom_target('cursor_data_h',
  input: 'cursor.pcf',
  output: 'cursor_data.h',
  command: [tool, '@INPUT@', '@OUTPUT@']
)
